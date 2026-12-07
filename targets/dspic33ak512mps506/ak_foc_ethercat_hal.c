#include "ak_foc_ethercat_board.h"
#include "mcu_hal/time.h"
#include "mcu_hal/gpio.h"
#include "mcu_hal/spi.h"
#include "mcu_hal/adc.h"
#include "mcu_hal/foc.h"
#include "mcu_hal/ethercat.h"
#include <stddef.h>

typedef struct {
    volatile uint32_t *tris, *lat, *port, *ansel, *odc, *pu, *pd;
    uint32_t mask;
} ak_pin_t;

static ak_pin_t ak_pin(uint8_t rp)
{
    ak_pin_t p;
    uint8_t bit = (uint8_t)((rp - 1u) & 15u);
    p.mask = UINT32_C(1) << bit;
    if (rp < 17u) {
        p.tris = &TRISA; p.lat = &LATA; p.port = &PORTA; p.ansel = &ANSELA;
        p.odc = &ODCA; p.pu = &CNPUA; p.pd = &CNPDA;
    } else if (rp < 33u) {
        p.tris = &TRISB; p.lat = &LATB; p.port = &PORTB; p.ansel = &ANSELB;
        p.odc = &ODCB; p.pu = &CNPUB; p.pd = &CNPDB;
    } else if (rp < 49u) {
        p.tris = &TRISC; p.lat = &LATC; p.port = &PORTC; p.ansel = NULL;
        p.odc = &ODCC; p.pu = &CNPUC; p.pd = &CNPDC;
    } else {
        p.tris = &TRISD; p.lat = &LATD; p.port = &PORTD; p.ansel = NULL;
        p.odc = &ODCD; p.pu = &CNPUD; p.pd = &CNPDD;
    }
    return p;
}

static void ak_pin_write(uint8_t rp, bool high)
{
    ak_pin_t p = ak_pin(rp);
    if (high) *p.lat |= p.mask; else *p.lat &= ~p.mask;
}

static bool ak_pin_read(uint8_t rp)
{
    ak_pin_t p = ak_pin(rp);
    return (*p.port & p.mask) != 0u;
}

static void ak_pin_input(uint8_t rp, bool analog)
{
    ak_pin_t p = ak_pin(rp);
    *p.tris |= p.mask; *p.odc &= ~p.mask; *p.pu &= ~p.mask; *p.pd &= ~p.mask;
    if (p.ansel) { if (analog) *p.ansel |= p.mask; else *p.ansel &= ~p.mask; }
}

static void ak_pin_output(uint8_t rp, bool high)
{
    ak_pin_t p = ak_pin(rp);
    ak_pin_write(rp, high);
    if (p.ansel) *p.ansel &= ~p.mask;
    *p.odc &= ~p.mask; *p.pu &= ~p.mask; *p.pd &= ~p.mask;
    *p.tris &= ~p.mask;
}

static bool ak_pps_output(uint8_t rp, uint8_t function)
{
    volatile uint32_t *reg = NULL;
    unsigned shift = ((rp - 1u) & 3u) * 8u;
    switch ((rp - 1u) / 4u) {
    case 0: reg = &RPOR0; break; case 1: reg = &RPOR1; break;
    case 2: reg = &RPOR2; break; case 4: reg = &RPOR4; break;
    case 5: reg = &RPOR5; break; case 6: reg = &RPOR6; break;
    case 8: reg = &RPOR8; break; case 9: reg = &RPOR9; break;
    case 10: reg = &RPOR10; break; case 12: reg = &RPOR12; break;
    case 13: reg = &RPOR13; break; case 14: reg = &RPOR14; break;
    default: return false;
    }
    RPCONbits.IOLOCK = 0u;
    if (RPCONbits.IOLOCK) return false;
    *reg = (*reg & ~(UINT32_C(0x7f) << shift)) | ((uint32_t)function << shift);
    RPCONbits.IOLOCK = 1u;
    return (((*reg >> shift) & 0x7fu) == function) && RPCONbits.IOLOCK;
}

static mcu_hal_tick_t ak_timer_now(void) { return TMR1; }

bool ak_foc_timebase_valid(void)
{
    return CLK1CONbits.COSC == 1u && CLK1CONbits.CLKRDY &&
           !CLK1CONbits.OSWEN && !CLK1CONbits.DIVSWEN && CLK1DIV == 0u &&
           T1CONbits.ON && !T1CONbits.TCS && !T1CONbits.TGATE &&
           T1CONbits.TCKPS == 1u && PR1 == UINT32_MAX;
}

static mcu_hal_status_t ak_deadline_check(const mcu_hal_deadline_t *dl)
{
    bool expired = false;
    mcu_hal_status_t s;
    if (!ak_foc_timebase_valid()) return MCU_HAL_ESTATE;
    s = mcu_hal_deadline_expired(dl, &expired);
    return (s != MCU_HAL_OK) ? s : (expired ? MCU_HAL_ETIMEOUT : MCU_HAL_OK);
}

#define WAIT_CLK(cond) do { \
    while (cond) { \
        mcu_hal_status_t _s = ak_deadline_check(&dl); \
        if (_s != MCU_HAL_OK) { ak_foc_platform_shutdown(); return _s; } \
    } \
} while (0)

mcu_hal_status_t ak_foc_platform_init(void)
{
    mcu_hal_deadline_t dl;
    mcu_hal_status_t s;
    const mcu_hal_time_source_t ts = { ak_timer_now, AK_FOC_TICK_US };

    if (mcu_hal_time_is_bound()) return MCU_HAL_EBUSY;

    ak_pin_output(AK_FOC_RP_GATE_EN, false);
    ak_pin_output(AK_FOC_RP_LAN9253_CS, true);
    ak_pin_input(AK_FOC_RP_LAN9253_IRQ, false);

    IEC1bits.T1IE = 0u;
    T1CON = 0u; TMR1 = 0u; PR1 = UINT32_MAX;
    T1CONbits.TCKPS = 1u;
    T1CONbits.ON = 1u;
    s = mcu_hal_time_bind(&ts);
    if (s != MCU_HAL_OK) { T1CONbits.ON = 0u; return s; }

    s = mcu_hal_deadline_start(&dl, 25000u);
    if (s != MCU_HAL_OK) { ak_foc_platform_shutdown(); return s; }

    PLL1CONbits.ON = 1u;
    OSCCTRLbits.PLL1EN = 1u;
    WAIT_CLK(!OSCCTRLbits.PLL1RDY);
    PLL1CONbits.FSCMEN = 0u;
    VCO1DIVbits.INTDIV = 1u;
    PLL1DIVbits.PLLFBDIV = 80u;
    PLL1DIVbits.PLLPRE = 1u;
    PLL1DIVbits.POSTDIV1 = 4u;
    PLL1DIVbits.POSTDIV2 = 1u;
    PLL1CONbits.DIVSWEN = 1u; WAIT_CLK(PLL1CONbits.DIVSWEN);
    PLL1CONbits.NOSC = 1u;
    PLL1CONbits.OSWEN = 1u;   WAIT_CLK(PLL1CONbits.OSWEN);
    PLL1CONbits.FOUTSWEN = 1u; WAIT_CLK(PLL1CONbits.FOUTSWEN);
    PLL1CONbits.PLLSWEN = 1u; WAIT_CLK(PLL1CONbits.PLLSWEN);
    WAIT_CLK(!PLL1CONbits.CLKRDY);

    CLK5DIV = 0u;
    CLK5CONbits.ON = 1u;
    CLK5CONbits.DIVSWEN = 1u; WAIT_CLK(CLK5CONbits.DIVSWEN);
    CLK5CONbits.NOSC = 5u;
    CLK5CONbits.OSWEN = 1u;   WAIT_CLK(CLK5CONbits.OSWEN);
    WAIT_CLK(!CLK5CONbits.CLKRDY);

    CLK6DIV = 0u;
    CLK6CONbits.ON = 1u;
    CLK6CONbits.DIVSWEN = 1u; WAIT_CLK(CLK6CONbits.DIVSWEN);
    CLK6CONbits.NOSC = 7u;
    CLK6CONbits.OSWEN = 1u;   WAIT_CLK(CLK6CONbits.OSWEN);
    WAIT_CLK(!CLK6CONbits.CLKRDY);

    return MCU_HAL_OK;
}
#undef WAIT_CLK

void ak_foc_platform_shutdown(void)
{
    mcu_hal_foc_hw_force_safe();
    ak_pin_write(AK_FOC_RP_GATE_EN, false);
    SPI1CON1bits.ON = 0u;
    AD1CONbits.ON = 0u;
    CLK5CONbits.ON = 0u;
    CLK6CONbits.ON = 0u;
    PLL1CONbits.ON = 0u;
    OSCCTRLbits.PLL1EN = 0u;
    T1CONbits.ON = 0u;
    mcu_hal_time_unbind();
}

mcu_hal_status_t mcu_hal_gpio_configure(mcu_hal_gpio_t pin, const mcu_hal_gpio_config_t *cfg)
{
    uint8_t rp;
    if (!cfg) return MCU_HAL_EINVAL;
    if (pin == AK_FOC_GPIO_GATE_EN) rp = AK_FOC_RP_GATE_EN;
    else if (pin == AK_FOC_GPIO_ECAT_IRQ) rp = AK_FOC_RP_LAN9253_IRQ;
    else return MCU_HAL_EINVAL;
    if (cfg->drive != MCU_HAL_GPIO_PUSH_PULL || cfg->analog || cfg->pull_up) return MCU_HAL_ENOTSUP;
    if (!ak_pps_output(rp, 0u)) return MCU_HAL_ESTATE;
    if (cfg->direction == MCU_HAL_GPIO_OUTPUT) ak_pin_output(rp, cfg->initial_level);
    else ak_pin_input(rp, false);
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t pin, bool level)
{
    if (pin == AK_FOC_GPIO_GATE_EN) { ak_pin_write(AK_FOC_RP_GATE_EN, level); return MCU_HAL_OK; }
    return MCU_HAL_EINVAL;
}

mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t pin, bool *level)
{
    if (!level) return MCU_HAL_EINVAL;
    if (pin == AK_FOC_GPIO_GATE_EN) { *level = ak_pin_read(AK_FOC_RP_GATE_EN); return MCU_HAL_OK; }
    if (pin == AK_FOC_GPIO_ECAT_IRQ) { *level = ak_pin_read(AK_FOC_RP_LAN9253_IRQ); return MCU_HAL_OK; }
    return MCU_HAL_EINVAL;
}

static bool s_spi_open;
static mcu_hal_spi_config_t s_spi_cfg;

mcu_hal_status_t mcu_hal_spi_open(uint8_t bus, const mcu_hal_spi_config_t *cfg)
{
    uint32_t brg;
    if (bus != 0u || !cfg || cfg->frequency_hz == 0u || !mcu_hal_timeout_is_valid(cfg->timeout_ticks))
        return MCU_HAL_EINVAL;
    if (s_spi_open) return MCU_HAL_EBUSY;
    if (cfg->cs_owner != MCU_HAL_SPI_CS_SOFTWARE || cfg->bit_order != MCU_HAL_SPI_MSB_FIRST)
        return MCU_HAL_ENOTSUP;

    SPI1CON1bits.ON = 0u;
    SPI1CON1 = 0u; SPI1CON2 = 0u; SPI1IMSK = 0u;
    SPI1STATbits.SPIROV = 0u;

    ak_pin_output(AK_FOC_RP_LAN9253_CS, true);
    ak_pin_output(AK_FOC_RP_LAN9253_SCK, false);
    ak_pin_output(AK_FOC_RP_LAN9253_MOSI, false);
    ak_pin_input(AK_FOC_RP_LAN9253_MISO, false);

    if (!ak_pps_output(AK_FOC_RP_LAN9253_CS, 0u) ||
        !ak_pps_output(AK_FOC_RP_LAN9253_MOSI, AK_FOC_PPS_SDO1) ||
        !ak_pps_output(AK_FOC_RP_LAN9253_SCK, AK_FOC_PPS_SCK1OUT))
        return MCU_HAL_ESTATE;

    RPCONbits.IOLOCK = 0u;
    RPINR14bits.SDI1R = AK_FOC_RP_LAN9253_MISO;
    RPINR14bits.SCK1R = AK_FOC_RP_LAN9253_SCK;
    RPCONbits.IOLOCK = 1u;

    brg = (4000000u / (2u * cfg->frequency_hz));
    if (brg > 0u) brg -= 1u;
    SPI1BRG = brg;

    SPI1CON1bits.MSTEN = 1u;
    SPI1CON1bits.ENHBUF = 1u;
    SPI1CON1bits.CKP = (cfg->mode == MCU_HAL_SPI_MODE2 || cfg->mode == MCU_HAL_SPI_MODE3) ? 1u : 0u;
    SPI1CON1bits.CKE = (cfg->mode == MCU_HAL_SPI_MODE0 || cfg->mode == MCU_HAL_SPI_MODE2) ? 1u : 0u;
    SPI1CON1bits.ON = 1u;

    s_spi_cfg = *cfg;
    s_spi_open = true;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_spi_transfer(uint8_t bus, const mcu_hal_spi_transfer_t *xfer)
{
    mcu_hal_deadline_t dl;
    mcu_hal_status_t st;
    size_t i;
    if (bus != 0u || !s_spi_open || !xfer || xfer->length == 0u) return MCU_HAL_EINVAL;

    st = mcu_hal_deadline_start(&dl, s_spi_cfg.timeout_ticks);
    if (st != MCU_HAL_OK) return st;

    ak_pin_write(AK_FOC_RP_LAN9253_CS, false);
    for (i = 0u; i < xfer->length; ++i) {
        uint8_t tx_b = xfer->tx ? xfer->tx[i] : xfer->fill_byte;
        uint8_t rx_b;
        while (SPI1STATbits.SPITBF) {
            st = ak_deadline_check(&dl);
            if (st != MCU_HAL_OK) { ak_pin_write(AK_FOC_RP_LAN9253_CS, true); return st; }
        }
        SPI1BUF = tx_b;
        while (SPI1STATbits.SPIRBE) {
            st = ak_deadline_check(&dl);
            if (st != MCU_HAL_OK) { ak_pin_write(AK_FOC_RP_LAN9253_CS, true); return st; }
        }
        rx_b = (uint8_t)SPI1BUF;
        if (xfer->rx) xfer->rx[i] = rx_b;
    }
    ak_pin_write(AK_FOC_RP_LAN9253_CS, true);
    return MCU_HAL_OK;
}

void mcu_hal_spi_close(uint8_t bus)
{
    if (bus == 0u) {
        ak_pin_write(AK_FOC_RP_LAN9253_CS, true);
        SPI1CON1bits.ON = 0u;
        s_spi_open = false;
    }
}

static bool s_adc_open;
static mcu_hal_adc_config_t s_adc_cfg;

mcu_hal_status_t mcu_hal_adc_open(uint8_t instance, const mcu_hal_adc_config_t *cfg)
{
    mcu_hal_deadline_t dl;
    mcu_hal_status_t st;
    if (instance != 0u || !cfg || cfg->reference_uv == 0u || !mcu_hal_timeout_is_valid(cfg->timeout_ticks))
        return MCU_HAL_EINVAL;
    if (s_adc_open) return MCU_HAL_EBUSY;

    AD1CON = 0u;
    AD1CH0CON1 = 0u; AD1CH0CON1bits.TRG1SRC = 1u; AD1CH0CON1bits.PINSEL = 0u; AD1CH0CON1bits.SAMC = 10u;
    AD1CH1CON1 = 0u; AD1CH1CON1bits.TRG1SRC = 1u; AD1CH1CON1bits.PINSEL = 1u; AD1CH1CON1bits.SAMC = 10u;
    AD1CH2CON1 = 0u; AD1CH2CON1bits.TRG1SRC = 1u; AD1CH2CON1bits.PINSEL = 2u; AD1CH2CON1bits.SAMC = 10u;
    AD1CONbits.ON = 1u;

    st = mcu_hal_deadline_start(&dl, cfg->timeout_ticks);
    if (st != MCU_HAL_OK) { AD1CONbits.ON = 0u; return st; }
    while (!AD1CONbits.ADRDY) {
        st = ak_deadline_check(&dl);
        if (st != MCU_HAL_OK) { AD1CONbits.ON = 0u; return st; }
    }
    s_adc_cfg = *cfg;
    s_adc_open = true;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_adc_read_raw(uint8_t instance, uint8_t channel, uint16_t *raw)
{
    mcu_hal_deadline_t dl;
    mcu_hal_status_t st;
    if (instance != 0u || !s_adc_open || !raw || channel > 2u) return MCU_HAL_EINVAL;
    st = mcu_hal_deadline_start(&dl, s_adc_cfg.timeout_ticks);
    if (st != MCU_HAL_OK) return st;

    if (channel == 0u) {
        AD1SWTRGbits.CH0TRG = 1u;
        while (!AD1STATbits.CH0RDY) { st = ak_deadline_check(&dl); if (st != MCU_HAL_OK) return st; }
        *raw = (uint16_t)(AD1CH0DATA & 0x0FFFu);
    } else if (channel == 1u) {
        AD1SWTRGbits.CH1TRG = 1u;
        while (!AD1STATbits.CH1RDY) { st = ak_deadline_check(&dl); if (st != MCU_HAL_OK) return st; }
        *raw = (uint16_t)(AD1CH1DATA & 0x0FFFu);
    } else {
        AD1SWTRGbits.CH2TRG = 1u;
        while (!AD1STATbits.CH2RDY) { st = ak_deadline_check(&dl); if (st != MCU_HAL_OK) return st; }
        *raw = (uint16_t)(AD1CH2DATA & 0x0FFFu);
    }
    return MCU_HAL_OK;
}

void mcu_hal_adc_close(uint8_t instance)
{
    if (instance == 0u) { AD1CONbits.ON = 0u; s_adc_open = false; }
}

static void pg_config_phase(volatile uint32_t *con, volatile uint32_t *iocon1,
                            volatile uint32_t *iocon2, volatile uint32_t *per,
                            volatile uint32_t *dc, volatile uint32_t *dt,
                            uint32_t period_ticks, uint32_t deadtime_ticks)
{
    *con = 0u;
    *per = period_ticks;
    *dc  = period_ticks / 2u;
    *dt  = ((deadtime_ticks & 0x7FFFu) << 16) | (deadtime_ticks & 0x7FFFu);
    *iocon1 = (UINT32_C(1) << 3) | (UINT32_C(1) << 2);
    *iocon2 = (UINT32_C(1) << 15) | (UINT32_C(1) << 14);
}

mcu_hal_status_t mcu_hal_foc_hw_open(uint32_t pwm_period_ticks, uint32_t deadtime_ticks)
{
    if (pwm_period_ticks < 400u || deadtime_ticks < MCU_HAL_FOC_DEADTIME_MIN_TICKS)
        return MCU_HAL_EINVAL;

    PCLKCON = 0u;
    PCLKCONbits.MCLKSEL = 1u;
    MPER = pwm_period_ticks;

    pg_config_phase(&PG1CON, &PG1IOCON1, &PG1IOCON2, &PG1PER, &PG1DC, &PG1DT, pwm_period_ticks, deadtime_ticks);
    pg_config_phase(&PG2CON, &PG2IOCON1, &PG2IOCON2, &PG2PER, &PG2DC, &PG2DT, pwm_period_ticks, deadtime_ticks);
    pg_config_phase(&PG3CON, &PG3IOCON1, &PG3IOCON2, &PG3PER, &PG3DC, &PG3DT, pwm_period_ticks, deadtime_ticks);

    PG1CONbits.MODSEL = 4u; PG1CONbits.CLKSEL = 1u; PG1CONbits.MSTEN = 1u;
    PG2CONbits.MODSEL = 4u; PG2CONbits.CLKSEL = 1u; PG2CONbits.SOCS = 1u;
    PG3CONbits.MODSEL = 4u; PG3CONbits.CLKSEL = 1u; PG3CONbits.SOCS = 1u;

    PG1EVT1bits.ADTR1EN1 = 1u;
    PG1TRIGA = pwm_period_ticks / 2u;

    PG1CONbits.ON = 1u;
    PG2CONbits.ON = 1u;
    PG3CONbits.ON = 1u;
    return MCU_HAL_OK;
}

void mcu_hal_foc_hw_force_safe(void)
{
    PG1IOCON2bits.OVRDAT = 0u; PG1IOCON2bits.OVRENH = 1u; PG1IOCON2bits.OVRENL = 1u;
    PG2IOCON2bits.OVRDAT = 0u; PG2IOCON2bits.OVRENH = 1u; PG2IOCON2bits.OVRENL = 1u;
    PG3IOCON2bits.OVRDAT = 0u; PG3IOCON2bits.OVRENH = 1u; PG3IOCON2bits.OVRENL = 1u;
    PG1STATbits.UPDREQ = 1u;
    PG2STATbits.UPDREQ = 1u;
    PG3STATbits.UPDREQ = 1u;
}

__attribute__((noinline))
void mcu_hal_foc_hw_apply_pwm(uint32_t du, uint32_t dv, uint32_t dw,
                              uint32_t ecat_state, uint32_t fault_mask)
{
    if (ecat_state == ECAT_AL_STATE_OP && fault_mask == 0u) {
        PG1DC = du;
        PG2DC = dv;
        PG3DC = dw;
        PG1IOCON2bits.OVRENH = 0u; PG1IOCON2bits.OVRENL = 0u;
        PG2IOCON2bits.OVRENH = 0u; PG2IOCON2bits.OVRENL = 0u;
        PG3IOCON2bits.OVRENH = 0u; PG3IOCON2bits.OVRENL = 0u;
        PG1STATbits.UPDREQ = 1u;
        PG2STATbits.UPDREQ = 1u;
        PG3STATbits.UPDREQ = 1u;
    } else {
        mcu_hal_foc_hw_force_safe();
    }
}

mcu_hal_status_t mcu_hal_foc_hw_sample_currents(int16_t *ia_q15, int16_t *ib_q15, uint16_t *vbus_raw)
{
    uint16_t raw_a = 0u, raw_b = 0u, raw_v = 0u;
    mcu_hal_status_t st;
    if (!ia_q15 || !ib_q15 || !vbus_raw) return MCU_HAL_EINVAL;
    st = mcu_hal_adc_read_raw(0u, 0u, &raw_a); if (st != MCU_HAL_OK) return st;
    st = mcu_hal_adc_read_raw(0u, 1u, &raw_b); if (st != MCU_HAL_OK) return st;
    st = mcu_hal_adc_read_raw(0u, 2u, &raw_v); if (st != MCU_HAL_OK) return st;
    *ia_q15 = (int16_t)(((int32_t)raw_a - 2048) << 4);
    *ib_q15 = (int16_t)(((int32_t)raw_b - 2048) << 4);
    *vbus_raw = raw_v;
    return MCU_HAL_OK;
}
