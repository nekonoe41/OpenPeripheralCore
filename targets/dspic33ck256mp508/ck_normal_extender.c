#include <xc.h>
#include <string.h>
#include "ck_normal_extender.h"
#include "ck_platform.h"
#if defined(CK_NATIVE_TOUCH)
#include "ck_touch_clock.h"
#endif

#ifndef CK_NORMAL_EXTENDER_HOOK
#define CK_NORMAL_EXTENDER_HOOK(event) ((void)(event))
#endif
#define CK_NE_RESET 1u
#define CK_NE_RX_READ 2u
#define CK_NE_TX_WRITE 3u
#define CK_NE_TIME_READ 4u

/* Exact DFP: Microchip.dsPIC33CK-MP_DFP 1.16.521,
 * xc16/support/dsPIC33C/h/p33CK256MP508.h.
 * Data sheet DS70005349J: tables 8-4/8-6/8-7, sections 17 and 22.
 */
static ck_normal_extender_t *s_image;

static volatile uint16_t *rpor(uint8_t rp)
{
    static volatile uint16_t *const ports[] = {
        &RPOR16, &RPOR17, &RPOR18, &RPOR19,
        &RPOR20, &RPOR21, &RPOR22, &RPOR23
    };
    return ports[(rp - 64u) / 2u];
}

static uint16_t rp_function(uint8_t rp)
{
    return (uint16_t)((*rpor(rp) >> ((rp & 1u) * 8u)) & 63u);
}

static void route_output(uint8_t rp, uint16_t function)
{
    unsigned shift = (rp & 1u) * 8u;
    volatile uint16_t *reg = rpor(rp);
    *reg = (uint16_t)((*reg & (uint16_t)~(UINT16_C(63) << shift)) |
                      (function << shift));
}

static uint16_t pin_mask(uint8_t rp)
{
    return (uint16_t)(UINT16_C(1) << (rp - 64u));
}

static bool routes_match(const ck_normal_extender_t *image)
{
    const ck_normal_extender_board_t *b = &image->board;
    return RPINR20bits.SCK1R == b->sck_rp &&
           RPINR20bits.SDI1R == b->mosi_rp && RPINR21bits.SS1R == b->ss_rp &&
           rp_function(b->miso_rp) == 5u && /* SDO1, table 8-7 */
           rp_function(b->sck_rp) == 0u && rp_function(b->mosi_rp) == 0u &&
           rp_function(b->ss_rp) == 0u && rp_function(b->ready_rp) == 0u;
}

static bool clock_matches(void)
{
#if defined(CK_NATIVE_TOUCH)
    return ck_touch_clock_is_ready();
#else
    return OSCCONbits.COSC == 0u && OSCCONbits.OSWEN == 0u &&
           CLKDIVbits.FRCDIV == 0u && CLKDIVbits.DOZEN == 0u;
#endif
}

/* Hardware continues counting through synchronous native calls. Read upper,
 * lower, upper to reject a rollover between 16-bit bus reads. No ISR or software
 * wrap extension is used. 32-bit modulo time: observe within half the domain.
 */
static mcu_hal_tick_t now_us(void)
{
    uint16_t high, low;
    do {
        high = CCP9TMRH;
        low = CCP9TMRL;
        CK_NORMAL_EXTENDER_HOOK(CK_NE_TIME_READ);
    } while (high != CCP9TMRH);
    return ((uint32_t)high << 16) | low;
}

bool ck_hal_platform_is_ready(void)
{
    return s_image != NULL && s_image->platform_ready && clock_matches() &&
           PMD2bits.CCP9MD == 0u && CCP9CON1Lbits.CCPON != 0u &&
           CCP9CON1Lbits.T32 == 1u && CCP9CON1Lbits.CLKSEL == 0u &&
#if defined(CK_NATIVE_TOUCH)
           CCP9CON1Lbits.TMRPS == 2u &&
#else
           CCP9CON1Lbits.TMRPS == 1u &&
#endif
           CCP9PRL == UINT16_MAX && CCP9PRH == UINT16_MAX && routes_match(s_image);
}

/* Symbol deliberately replaces ck_platform.c in this separate image. */
mcu_hal_status_t ck_hal_platform_initialize(void)
{
    return ck_hal_platform_is_ready() ? MCU_HAL_OK : MCU_HAL_ESTATE;
}

static bool selected(void *context)
{
    const ck_normal_extender_t *image = context;
    return (PORTD & image->ss_mask) == 0u;
}

static bool rx_ready(void *context)
{
    (void)context;
    return SPI1STATLbits.SPIRBE == 0u;
}

static uint8_t read_byte(void *context)
{
    uint8_t value;
    (void)context;
    value = (uint8_t)SPI1BUFL;
    CK_NORMAL_EXTENDER_HOOK(CK_NE_RX_READ);
    return value;
}

static bool tx_ready(void *context)
{
    (void)context;
    return SPI1STATLbits.SPITBF == 0u;
}

static void write_byte(void *context, uint8_t value)
{
    (void)context;
    SPI1BUFL = value;
    CK_NORMAL_EXTENDER_HOOK(CK_NE_TX_WRITE);
}

static uint32_t faults(void *context)
{
    const ck_normal_extender_t *image = context;
    return (SPI1STATLbits.SPIROV ? UINT32_C(1) : 0u) |
           (SPI1STATLbits.SPITUR ? UINT32_C(2) : 0u) |
           (SPI1STATLbits.FRMERR ? UINT32_C(4) : 0u) |
           (!routes_match(image) || !clock_matches() ? UINT32_C(8) : 0u);
}

static void set_ready(void *context, bool ready)
{
    const ck_normal_extender_t *image = context;
    if (ready) LATD |= image->ready_mask;
    else LATD &= (uint16_t)~image->ready_mask;
}

static void stop(void *context)
{
    const ck_normal_extender_t *image = context;
    set_ready(context, false);
    SPI1CON1Lbits.SPIEN = 0u;
    /* Explicit high impedance after disable, independent of peripheral mux. */
    TRISD |= image->miso_mask;
}

static mcu_hal_status_t restart(void *context)
{
    ck_normal_extender_t *image = context;
    if (selected(context)) return MCU_HAL_EBUSY;
    if (!ck_hal_platform_is_ready()) return MCU_HAL_ESTATE;
    stop(context);
    /* Clearing SPIEN resets the module and FIFOs (reg 17-1). There is no
     * hardware synchronization wait on these CPU-clocked CK SFR writes.
     * Mode 0, MSB first, enhanced 8-bit slave; SSEN gates SDO in hardware.
     */
    SPI1CON1L = 0u;
    SPI1CON1H = 0u;
    SPI1CON2L = 0u;
    SPI1IMSKL = 0u;
    SPI1IMSKH = 0u;
    SPI1STATLbits.SPIROV = 0u;
    SPI1STATLbits.SPITUR = 0u;
    SPI1STATLbits.FRMERR = 0u;
    SPI1CON1Lbits.MSTEN = 0u;
    SPI1CON1Lbits.SMP = 0u;
    SPI1CON1Lbits.CKP = 0u;
    SPI1CON1Lbits.CKE = 1u;
    SPI1CON1Lbits.SSEN = 1u;
    SPI1CON1Lbits.ENHBUF = 1u;
    CK_NORMAL_EXTENDER_HOOK(CK_NE_RESET);
    if (selected(context)) return MCU_HAL_EBUSY;
    TRISD &= (uint16_t)~image->miso_mask;
    SPI1CON1Lbits.SPIEN = 1u;
    return MCU_HAL_OK;
}

static mcu_hal_status_t validate(const ck_normal_extender_board_t *b)
{
    uint8_t pins[5];
    size_t i, j;
    const pe_profile_t *p;
    mcu_hal_pwm_actual_t actual;
    const mcu_hal_pwm_constraints_t constraints = {
        CK_FCY_HZ, 2u, 65535u, {1u}, 1u, true, true
    };
    if (b == NULL || b->authority == NULL || b->authority[0] == '\0' ||
        !b->routing_reviewed || (!b->timing_reviewed && !b->evaluation_timing) ||
        !b->resources_reviewed ||
        (b->host_session ? b->next_session != NULL : b->next_session == NULL))
        return MCU_HAL_ESTATE;
    pins[0] = b->sck_rp; pins[1] = b->mosi_rp; pins[2] = b->miso_rp;
    pins[3] = b->ss_rp; pins[4] = b->ready_rp;
    for (i = 0u; i < 5u; ++i) {
        if (pins[i] < 64u || pins[i] > 79u || pins[i] == CK_NE_GPIO_RP)
            return MCU_HAL_ENOTSUP;
#if defined(CK_NORMAL_EXTENDER_DM330030)
        /* Both UART nets are physically attached to MCP2221A, including an
         * external transmitter on RD3. Do not allow them as bench link pins. */
        if (pins[i] == 67u || pins[i] == 68u) return MCU_HAL_ENOTSUP;
#endif
        for (j = 0u; j < i; ++j)
            if (pins[i] == pins[j]) return MCU_HAL_EINVAL;
    }
    /* 10 kHz is an initial software ceiling, NOT a measured hardware rating.
     * Board review must establish the WCET and host timing at or below it.
     * Require at least two owner observations per byte and both CS phases.
     */
    if (b->max_sck_hz == 0u || b->max_sck_hz > UINT32_C(10000) ||
        b->max_poll_us == 0u || b->max_poll_us > UINT32_C(1000000) ||
        (uint64_t)b->max_poll_us * b->max_sck_hz > UINT32_C(4000000) ||
        b->min_ss_high_us < 2u * b->max_poll_us ||
        b->min_ss_setup_us < 2u * b->max_poll_us) return MCU_HAL_ERANGE;
    p = &b->profile;
    if (p->capabilities & ~(PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC | PE_CAP_TOUCH))
        return MCU_HAL_ENOTSUP;
    if (((p->capabilities & PE_CAP_TOUCH) != 0u) != (b->initialize_touch != NULL))
        return MCU_HAL_EINVAL;
#if defined(CK_NATIVE_TOUCH)
    /* Native acquisition owns shared ADC/PTG/DMA1..3/SCCP3..4. */
    if (p->capabilities & PE_CAP_ADC) return MCU_HAL_ENOTSUP;
#endif
    if (!mcu_hal_timeout_is_valid(p->lease_ticks)) return MCU_HAL_EINVAL;
    if ((p->capabilities & PE_CAP_GPIO) &&
        (p->gpio_pin != CK_GPIO_STATUS || p->gpio_config.analog ||
         p->gpio_config.pull_up || p->gpio_config.drive != MCU_HAL_GPIO_PUSH_PULL ||
         p->gpio_config.direction != MCU_HAL_GPIO_OUTPUT)) return MCU_HAL_ENOTSUP;
    if ((p->capabilities & PE_CAP_PWM) &&
        (p->pwm_instance != 0u || p->pwm_channel != 0u ||
         p->pwm_config.timeout_ticks >= p->lease_ticks ||
         mcu_hal_pwm_quantize(&p->pwm_config, &constraints, &actual) != MCU_HAL_OK ||
         actual.period_ticks < 16u))
        return MCU_HAL_ENOTSUP;
    if ((p->capabilities & PE_CAP_ADC) &&
        (p->adc_instance != 0u || p->adc_channel != 0u ||
         p->adc_full_scale != 4095u || p->adc_config.reference != MCU_HAL_ADC_REF_VDD ||
         p->adc_config.reference_uv < UINT32_C(3000000) ||
         p->adc_config.reference_uv > UINT32_C(3600000) ||
         !mcu_hal_timeout_is_valid(p->adc_config.timeout_ticks) ||
         p->adc_config.timeout_ticks >= p->lease_ticks)) return MCU_HAL_ENOTSUP;
    return MCU_HAL_OK;
}

mcu_hal_status_t ck_normal_extender_initialize(
    ck_normal_extender_t *image, const ck_normal_extender_board_t *board)
{
    mcu_hal_status_t status;
    uint32_t session = 0u;
    uint16_t mask;
    const mcu_hal_time_source_t time = {now_us, 1u};
    pe_spi_hw_t hw;
    if (image == NULL) return MCU_HAL_EINVAL;
    if (s_image != NULL || mcu_hal_time_is_bound()) return MCU_HAL_EBUSY;
    status = validate(board);
    if (status != MCU_HAL_OK) return status;
    /* This is a reset-entry image. Never silently steal a live peripheral. */
    if (!clock_matches() || SPI1CON1Lbits.SPIEN || CCP9CON1Lbits.CCPON ||
        PG1CONLbits.ON || PCLKCONbits.LOCK) return MCU_HAL_ESTATE;
    if (!board->host_session) {
        status = board->next_session(&session);
        if (status != MCU_HAL_OK || session == 0u)
            return status != MCU_HAL_OK ? status : MCU_HAL_ESTATE;
    }
    memset(image, 0, sizeof(*image));
    image->board = *board;
    image->sck_mask = pin_mask(board->sck_rp);
    image->mosi_mask = pin_mask(board->mosi_rp);
    image->miso_mask = pin_mask(board->miso_rp);
    image->ss_mask = pin_mask(board->ss_rp);
    image->ready_mask = pin_mask(board->ready_rp);
    s_image = image;
    mask = image->sck_mask | image->mosi_mask | image->miso_mask |
           image->ss_mask | image->ready_mask;
    /* Inputs first; never drive host SCK, MOSI or SS. READY starts low. */
    TRISD |= mask;
    LATD &= (uint16_t)~image->ready_mask;
    ANSELD &= (uint16_t)~mask;
    ODCD &= (uint16_t)~mask;
    __builtin_write_RPCON(UINT16_C(0x0000));
    route_output(board->sck_rp, 0u);
    route_output(board->mosi_rp, 0u);
    route_output(board->ss_rp, 0u);
    route_output(board->ready_rp, 0u);
    route_output(board->miso_rp, 5u);
    RPINR20bits.SCK1R = board->sck_rp;
    RPINR20bits.SDI1R = board->mosi_rp;
    RPINR21bits.SS1R = board->ss_rp;
    if (board->profile.capabilities & PE_CAP_GPIO) route_output(CK_NE_GPIO_RP, 0u);
    __builtin_write_RPCON(UINT16_C(0x0800));
    if (!routes_match(image)) return MCU_HAL_ESTATE;
    TRISD &= (uint16_t)~image->ready_mask;
    if (board->profile.capabilities & PE_CAP_GPIO) {
        if (board->profile.gpio_safe_level) LATD |= CK_NE_GPIO_MASK;
        else LATD &= (uint16_t)~CK_NE_GPIO_MASK;
        ANSELD &= (uint16_t)~CK_NE_GPIO_MASK;
        ODCD &= (uint16_t)~CK_NE_GPIO_MASK;
        TRISD &= (uint16_t)~CK_NE_GPIO_MASK;
    }
    if (board->profile.capabilities & PE_CAP_PWM) {
        PG1IOCONHbits.PENH = 0u;
        ANSELB &= (uint16_t)~CK_PWM1H_MASK;
        TRISB |= CK_PWM1H_MASK;
        /* FOSC=8 MHz, DIVSEL=0 => /2=4 MHz. Set PG clock after native open,
         * which resets PG1CONL. See DS70005349J regs 12-1 and 12-12. */
        PCLKCON = 0u;
    }
    PMD1bits.SPI1MD = 0u;
    PMD2bits.CCP9MD = 0u;
    IEC0bits.SPI1RXIE = 0u;
    IEC0bits.SPI1TXIE = 0u;
    IEC7bits.SPI1IE = 0u;
    IEC11bits.CCP9IE = 0u;
    IEC11bits.CCT9IE = 0u;
    CCP9CON1L = 0u;
    CCP9CON1H = 0u;
    CCP9CON2L = 0u;
    CCP9CON2H = 0u;
    CCP9CON3L = 0u;
    CCP9CON3H = 0u;
    CCP9TMRL = 0u;
    CCP9TMRH = 0u;
    CCP9PRL = UINT16_MAX;
    CCP9PRH = UINT16_MAX;
    CCP9CON1Lbits.T32 = 1u;
#if defined(CK_NATIVE_TOUCH)
    CCP9CON1Lbits.TMRPS = 2u; /* FP=16 MHz /16 => 1 MHz */
#else
    CCP9CON1Lbits.TMRPS = 1u; /* FP=4 MHz /4 => 1 MHz */
#endif
    CCP9CON1Lbits.CCPON = 1u;
    image->platform_ready = true;
    status = mcu_hal_time_bind(&time);
    if (status != MCU_HAL_OK) return status;
#if defined(CK_NORMAL_EXTENDER_DM330030)
    /* AN0 is also OA1OUT. The evaluation jumper connects the on-board pot
     * here; explicitly disable all op amps before enabling the ADC input. */
    AMPCON1L = 0u;
#endif
    if (board->initialize_touch != NULL) {
        status = board->initialize_touch(&image->board.profile.touch);
        if (status != MCU_HAL_OK) return status;
    }
    status = board->host_session ?
        pe_init_host_session(&image->service, &image->board.profile) :
        pe_init(&image->service, &image->board.profile, session);
    if (status != MCU_HAL_OK) return status; /* pe_init attempts owned safe actions */
    if (board->profile.capabilities & PE_CAP_PWM) PG1CONLbits.CLKSEL = 2u;
    memset(&hw, 0, sizeof(hw));
    hw.context = image;
    hw.selected = selected;
    hw.rx_ready = rx_ready;
    hw.read_byte = read_byte;
    hw.tx_ready = tx_ready;
    hw.write_byte = write_byte;
    hw.faults = faults;
    hw.restart = restart;
    hw.stop = stop;
    hw.set_ready = set_ready;
    return pe_spi_transport_init(&image->transport, &image->service, &hw);
}

void ck_normal_extender_poll(ck_normal_extender_t *image)
{
    if (image == NULL || image != s_image || !image->transport.initialized) return;
    if (!ck_hal_platform_is_ready()) {
        /* A frozen/misconfigured clock cannot expire a software lease. Latch
         * a terminal fault and use direct safe callbacks before unbinding it. */
        pe_spi_transport_stop(&image->transport);
        pe_report_hardware_fault(&image->service, MCU_HAL_ESTATE);
        if (image->board.profile.touch) mcu_hal_touch_unbind(image->board.profile.touch);
        image->platform_ready = false;
        mcu_hal_time_unbind();
        return;
    }
    pe_spi_transport_poll(&image->transport);
}
