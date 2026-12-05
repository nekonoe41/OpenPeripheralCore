#include "ak_normal_extender_internal.h"
#include <stddef.h>

const ak_normal_extender_board_t *ak_ne_board;
static ak_normal_extender_board_t s_board;
static bool s_initialized;

bool ak_ne_pin_valid(uint8_t rp)
{
#if defined(AK_NORMAL_EXTENDER_MC106)
    /* DS70005539C 64-pin MC106: all 12 A/B/C and 13 D RP pads bonded. */
    return (rp >= 1u && rp <= 12u) || (rp >= 17u && rp <= 28u) ||
           (rp >= 33u && rp <= 44u) || (rp >= 49u && rp <= 61u);
#else
    return (rp >= 1u && rp <= 10u) || (rp >= 17u && rp <= 24u) ||
           (rp >= 33u && rp <= 40u) || (rp >= 49u && rp <= 57u);
#endif
}

typedef struct {
    volatile uint32_t *tris, *lat, *port, *ansel, *odc, *pu, *pd;
    uint32_t mask;
} pin_t;

static pin_t pin(uint8_t rp)
{
    pin_t p;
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

void ak_ne_pin_write(uint8_t rp, bool high)
{
    pin_t p = pin(rp);
    if (high) *p.lat |= p.mask; else *p.lat &= ~p.mask;
}
bool ak_ne_pin_read(uint8_t rp) { pin_t p = pin(rp); return (*p.port & p.mask) != 0; }
void ak_ne_pin_input(uint8_t rp, bool analog)
{
    pin_t p = pin(rp);
    *p.tris |= p.mask; *p.odc &= ~p.mask; *p.pu &= ~p.mask; *p.pd &= ~p.mask;
    if (p.ansel) { if (analog) *p.ansel |= p.mask; else *p.ansel &= ~p.mask; }
}
void ak_ne_pin_output(uint8_t rp, bool high)
{
    pin_t p = pin(rp);
    ak_ne_pin_write(rp, high);
    if (p.ansel) *p.ansel &= ~p.mask;
    *p.odc &= ~p.mask; *p.pu &= ~p.mask; *p.pd &= ~p.mask;
    *p.tris &= ~p.mask;
}

bool ak_ne_pps_output(uint8_t rp, uint8_t function)
{
    volatile uint32_t *reg = NULL;
    unsigned shift = ((rp - 1u) & 3u) * 8u;
    switch ((rp - 1u) / 4u) {
    case 0: reg = &RPOR0; break; case 1: reg = &RPOR1; break;
    case 2: reg = &RPOR2; break; case 4: reg = &RPOR4; break;
    case 5: reg = &RPOR5; break; case 8: reg = &RPOR8; break;
    case 9: reg = &RPOR9; break; case 12: reg = &RPOR12; break;
    case 13: reg = &RPOR13; break; case 14: reg = &RPOR14; break;
#if defined(AK_NORMAL_EXTENDER_MC106)
    case 6: reg = &RPOR6; break; case 10: reg = &RPOR10; break;
    case 15: reg = &RPOR15; break;
#endif
    default: return false;
    }
    RPCONbits.IOLOCK = 0u;
    if (RPCONbits.IOLOCK) return false;
    *reg = (*reg & ~(UINT32_C(0x7f) << shift)) | ((uint32_t)function << shift);
    RPCONbits.IOLOCK = 1u;
    return ((*reg >> shift) & 0x7fu) == function && RPCONbits.IOLOCK;
}

static mcu_hal_tick_t timer_now(void) { return AK_NE_TIMER_READ(); }
mcu_hal_status_t ak_ne_deadline(const mcu_hal_deadline_t *deadline)
{
    bool expired;
    mcu_hal_status_t s = mcu_hal_deadline_expired(deadline, &expired);
    return s != MCU_HAL_OK ? s : expired ? MCU_HAL_ETIMEOUT : MCU_HAL_OK;
}

static void set_ready(void *ctx, bool ready)
{ (void)ctx; ak_ne_pin_write(ak_ne_board->ready_rp, ready); }
static bool selected(void *ctx) { (void)ctx; return !ak_ne_pin_read(ak_ne_board->ss_rp); }
static bool rx_ready(void *ctx) { (void)ctx; return SPI1STATbits.SPIRBE == 0u; }
static uint8_t read_byte(void *ctx)
{
    uint8_t byte; (void)ctx;
    byte = (uint8_t)SPI1BUF; AK_NE_HOOK(AK_NE_SPI_READ); return byte;
}
static bool tx_ready(void *ctx) { (void)ctx; return SPI1STATbits.SPITBF == 0u; }
static void write_byte(void *ctx, uint8_t byte)
{ (void)ctx; SPI1BUF = byte; AK_NE_HOOK(AK_NE_SPI_WRITE); }
static uint32_t faults(void *ctx)
{
    (void)ctx;
    return (SPI1STATbits.SPIROV ? 1u : 0u) |
           (SPI1STATbits.SPITUR ? 2u : 0u) |
           (SPI1STATbits.FRMERR ? 4u : 0u);
}
static void spi_stop(void *ctx)
{
    (void)ctx;
    SPI1CON1bits.ON = 0u;
    if (ak_ne_board) {
        ak_ne_pin_input(ak_ne_board->sdo_rp, false);
        ak_ne_pin_write(ak_ne_board->ready_rp, false);
    }
}
static mcu_hal_status_t restart(void *ctx)
{
    mcu_hal_deadline_t d;
    mcu_hal_status_t s;
    (void)ctx;
    if (!ak_ne_board || selected(NULL)) return MCU_HAL_ESTATE;
    s = mcu_hal_deadline_start(&d, 5000u); /* 10 ms, real Timer1 ticks */
    if (s != MCU_HAL_OK) return s;
    spi_stop(NULL);
    SPI1CON1 = 0u; SPI1CON2 = 0u; SPI1IMSK = 0u;
    AK_NE_HOOK(AK_NE_SPI_RESET);
    while (SPI1STATbits.SPIRBE == 0u) {
        (void)read_byte(NULL);
        s = ak_ne_deadline(&d);
        if (s != MCU_HAL_OK) return s;
    }
    SPI1STATbits.SPIROV = 0u;
    SPI1STATbits.SPITUR = 0u;
    SPI1STATbits.FRMERR = 0u;
    SPI1CON1bits.MSTEN = 0u;
    SPI1CON1bits.SSEN = 1u;
    SPI1CON1bits.ENHBUF = 1u;
    SPI1CON1bits.CKP = ak_ne_board->spi_mode >= 2u;
    SPI1CON1bits.CKE = (ak_ne_board->spi_mode & 1u) == 0u;
    /* MODE16/MODE32/SMP/FRMEN/AUDEN/IGNROV/IGNTUR remain zero. */
    if (selected(NULL)) return MCU_HAL_EBUSY;
    ak_ne_pin_output(ak_ne_board->sdo_rp, false);
    SPI1CON1bits.ON = 1u;
    return MCU_HAL_OK;
}

static bool board_valid(const ak_normal_extender_board_t *b)
{
    uint8_t pins[8]; unsigned count = 5u, i, j;
    if (!b || !b->reviewed || b->spi_mode > 3u ||
        !mcu_hal_timeout_is_valid(b->profile.lease_ticks) ||
        (b->profile.capabilities & ~(PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC))) return false;
    pins[0] = b->ss_rp; pins[1] = b->sck_rp; pins[2] = b->sdi_rp;
    pins[3] = b->sdo_rp; pins[4] = b->ready_rp;
    if (b->profile.capabilities & PE_CAP_GPIO) {
        if (b->profile.gpio_pin != AK_NORMAL_EXTENDER_GPIO_TOKEN ||
            (b->profile.gpio_config.direction != MCU_HAL_GPIO_INPUT &&
             b->profile.gpio_config.direction != MCU_HAL_GPIO_OUTPUT) ||
            b->profile.gpio_config.drive != MCU_HAL_GPIO_PUSH_PULL ||
            b->profile.gpio_config.analog || b->profile.gpio_config.pull_up) return false;
        pins[count++] = b->gpio_rp;
    }
    if (b->profile.capabilities & PE_CAP_PWM) {
        if (b->profile.pwm_instance || b->profile.pwm_channel ||
            !b->profile.pwm_config.frequency_hz ||
            b->profile.pwm_config.frequency_hz > 2000000u ||
            b->profile.pwm_config.duty_ppm > MCU_HAL_PWM_DUTY_SCALE_PPM ||
            b->profile.pwm_config.alignment != MCU_HAL_PWM_ALIGNMENT_EDGE ||
            b->profile.pwm_config.polarity != MCU_HAL_PWM_POLARITY_ACTIVE_HIGH ||
            b->profile.pwm_config.stop_state != MCU_HAL_PWM_STOP_INACTIVE ||
            !mcu_hal_timeout_is_valid(b->profile.pwm_config.timeout_ticks) ||
            b->profile.pwm_config.timeout_ticks >= b->profile.lease_ticks) return false;
        pins[count++] = b->pwm_rp;
    }
    if (b->profile.capabilities & PE_CAP_ADC) {
        if (b->profile.adc_instance || b->profile.adc_channel ||
            b->profile.adc_full_scale != 4095u ||
            !b->profile.adc_config.reference_uv ||
            !mcu_hal_timeout_is_valid(b->profile.adc_config.timeout_ticks) ||
            b->profile.adc_config.timeout_ticks >= b->profile.lease_ticks ||
            b->profile.adc_config.reference != MCU_HAL_ADC_REF_VDD) return false;
        pins[count++] = AK_NORMAL_EXTENDER_ADC_RP;
    }
    for (i = 0; i < count; ++i) {
        if (!ak_ne_pin_valid(pins[i])) return false;
        for (j = 0; j < i; ++j) if (pins[i] == pins[j]) return false;
    }
    return true;
}

static mcu_hal_status_t initialize(
    const ak_normal_extender_board_t *board, uint32_t fresh_session,
    pe_t *service, pe_spi_transport_t *transport, bool host_session)
{
    mcu_hal_status_t s;
    const mcu_hal_time_source_t time = { timer_now, AK_NORMAL_EXTENDER_TICK_US };
    const pe_spi_hw_t hardware = { NULL, set_ready, selected, rx_ready, read_byte,
        tx_ready, write_byte, faults, restart, spi_stop };
    if (s_initialized || mcu_hal_time_is_bound()) return MCU_HAL_EBUSY;
    if (!service || !transport || (!fresh_session && !host_session) || !board_valid(board))
        return MCU_HAL_EINVAL;
    /* This standalone reset-clock image does not change the CPU clock. */
    if (CLK1CONbits.COSC != 1u || CLK1CONbits.CLKRDY == 0u ||
        CLK1CONbits.OSWEN || CLK1CONbits.DIVSWEN || CLK1DIV != 0u ||
        T1CONbits.ON || SPI1CON1bits.ON || CCP1CON1bits.ON || AD1CONbits.ON)
        return MCU_HAL_ESTATE;
    s_board = *board; ak_ne_board = &s_board;
    /* IRQs explicitly disabled; SPI is owner-task polling, Timer1 free-runs. */
    IEC1bits.SPI1RXIE = 0u; IEC2bits.SPI1TXIE = 0u; IEC2bits.SPI1IE = 0u;
    IEC1bits.T1IE = 0u;
    T1CON = 0u; TMR1 = 0u; PR1 = UINT32_MAX;
    T1CONbits.TCKPS = 1u; T1CONbits.ON = 1u;
    s = mcu_hal_time_bind(&time);
    if (s != MCU_HAL_OK) { T1CONbits.ON = 0u; ak_ne_board = NULL; return s; }
    ak_ne_hal_reset();
    ak_ne_pin_output(board->ready_rp, false);
    ak_ne_pin_input(board->ss_rp, false);
    ak_ne_pin_input(board->sck_rp, false);
    ak_ne_pin_input(board->sdi_rp, false);
    ak_ne_pin_input(board->sdo_rp, false);
    /* Clear previous output routes on all inputs, never drive host SS/SCK. */
    if (!ak_ne_pps_output(board->ready_rp, 0u) ||
        !ak_ne_pps_output(board->ss_rp, 0u) || !ak_ne_pps_output(board->sck_rp, 0u) ||
        !ak_ne_pps_output(board->sdi_rp, 0u) || !ak_ne_pps_output(board->sdo_rp, 13u)) {
        ak_normal_extender_shutdown(); return MCU_HAL_ESTATE;
    }
    RPCONbits.IOLOCK = 0u;
    RPINR10bits.SDI1R = board->sdi_rp; RPINR10bits.SCK1R = board->sck_rp;
    RPINR10bits.SS1R = board->ss_rp;
    RPCONbits.IOLOCK = 1u;
    if (RPINR10bits.SDI1R != board->sdi_rp || RPINR10bits.SCK1R != board->sck_rp ||
        RPINR10bits.SS1R != board->ss_rp || !RPCONbits.IOLOCK) {
        ak_normal_extender_shutdown(); return MCU_HAL_ESTATE;
    }
    s = host_session ? pe_init_host_session(service, &board->profile) :
                       pe_init(service, &board->profile, fresh_session);
    if (s == MCU_HAL_OK) {
        s = pe_spi_transport_init(transport, service, &hardware);
        /* Evaluation hosts can still hold SS low during target power-up.
         * Keep safe native resources and the initialized transport alive;
         * poll will prepare exactly once SS is released, without re-opening
         * clocks/peripherals or treating the partial frame as a command. */
        if (host_session && s == MCU_HAL_EBUSY && transport->initialized)
            s = MCU_HAL_OK;
    }
    if (s != MCU_HAL_OK) { ak_normal_extender_shutdown(); return s; }
    s_initialized = true;
    ak_ne_pin_write(board->ready_rp, pe_spi_transport_ready(transport));
    return MCU_HAL_OK;
}

mcu_hal_status_t ak_normal_extender_initialize(
    const ak_normal_extender_board_t *board, uint32_t fresh_session,
    pe_t *service, pe_spi_transport_t *transport)
{
    return initialize(board, fresh_session, service, transport, false);
}
mcu_hal_status_t ak_normal_extender_initialize_host_session(
    const ak_normal_extender_board_t *board,
    pe_t *service, pe_spi_transport_t *transport)
{
    return initialize(board, 0u, service, transport, true);
}

void ak_normal_extender_poll(pe_spi_transport_t *transport)
{
    if (!s_initialized || !transport) return;
    pe_spi_transport_poll(transport);
}
void ak_normal_extender_shutdown(void)
{
    if (!ak_ne_board) return;
    spi_stop(NULL);
    if (ak_ne_board) {
        if (ak_ne_board->profile.capabilities & PE_CAP_GPIO)
            ak_ne_pin_write(ak_ne_board->gpio_rp, ak_ne_board->profile.gpio_safe_level);
        mcu_hal_pwm_close(0u, 0u); mcu_hal_adc_close(0u);
    }
    T1CONbits.ON = 0u; mcu_hal_time_unbind();
    ak_ne_board = NULL; s_initialized = false;
}
