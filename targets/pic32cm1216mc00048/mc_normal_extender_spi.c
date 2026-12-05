#include <xc.h>
#include <stddef.h>
#include "pio/pic32cm1216mc00048.h"
#include "mc_board.h"
#include "mc_platform.h"
#include "mc_normal_extender.h"

/* Exact authority: Microchip PIC32CM-MC_DFP 1.5.244, device
 * PIC32CM1216MC00048, component/sercom.h and pio/pic32cm1216mc00048.h.
 * DS60001638E sections 31.6.2.6.2, 31.6.3.2, 31.6.3.6, 31.7.
 */
#ifndef MC_NE_HOOK
#define MC_NE_HOOK(event) ((void)(event))
#endif
#define MC_NE_HOOK_SYNC 1u
#define MC_NE_HOOK_RESET 2u
#define MC_NE_HOOK_ENABLE 3u
#define MC_NE_HOOK_WRITE 4u
#define MC_NE_HOOK_READ 5u
#ifndef MC_NORMAL_EXTENDER_TEST
#define MC_NE_CLEAR_FLAGS(mask) (MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG = (mask))
#define MC_NE_CLEAR_STATUS(mask) (MC_NE_SERCOM_REGS->SPI.SERCOM_STATUS = (mask))
#else
#define MC_NE_CLEAR_FLAGS(mask) \
    (MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG &= (uint8_t)~(mask))
#define MC_NE_CLEAR_STATUS(mask) \
    (MC_NE_SERCOM_REGS->SPI.SERCOM_STATUS &= (uint16_t)~(mask))
#endif

#define MC_NE_FAULT_OVERFLOW UINT32_C(1)
#define MC_NE_FAULT_ERROR UINT32_C(2)
#define MC_NE_FAULT_BOUNDARY UINT32_C(4)
#define MC_NE_FAULT_PRELOAD UINT32_C(8)

typedef struct {
    mc_normal_extender_board_t board;
    uint8_t miso_pin, ss_pin;
    bool observed_selection, first_byte_written;
    uint32_t fault;
} mc_ne_spi_t;
static mc_ne_spi_t s_spi;
static bool s_ready;
static volatile mcu_hal_tick_t s_milliseconds;

void SysTick_Handler(void) { ++s_milliseconds; }
static mcu_hal_tick_t now_ms(void) { return s_milliseconds; }
bool mc_normal_extender_platform_ready(void) { return s_ready; }

static void mux_pin(uint8_t pin, uint8_t mux, bool input)
{
    port_group_registers_t *const group = &PORT_REGS->GROUP[0];
    const uint8_t shift = (uint8_t)((pin & 1u) * 4u);
    const uint8_t mask = (uint8_t)(0x0fu << shift);
    /* DS60001638E 27.6.1, Fig 27-3: PMUX selects the peripheral's entire
     * Data+Config line bundle, replacing PORT direction/output. Keep the GPIO
     * fallback input; SERCOM controls MISO OE (tri-stated while SS high per
     * 31.6.2.6.2). Clearing PMUXEN in stop therefore returns to high impedance. */
    group->PORT_DIRCLR = UINT32_C(1) << pin;
    group->PORT_PMUX[pin >> 1u] =
        (uint8_t)((group->PORT_PMUX[pin >> 1u] & (uint8_t)~mask) |
                  (uint8_t)(mux << shift));
    group->PORT_PINCFG[pin] = PORT_PINCFG_PMUXEN_Msk |
        (input ? PORT_PINCFG_INEN_Msk : 0u);
}

static uint8_t pad_mux(uint8_t pad, uint8_t pin)
{
#ifdef MC_NORMAL_EXTENDER_EV15N46A
    static const uint8_t mux[4] = {
        MUX_PA16C_SERCOM1_PAD0, MUX_PA17C_SERCOM1_PAD1,
        MUX_PA18C_SERCOM1_PAD2, MUX_PA19C_SERCOM1_PAD3
    };
    (void)pin;
    return mux[pad];
#else
    static const uint8_t lower[4] = {
        MUX_PA04D_SERCOM0_PAD0, MUX_PA05D_SERCOM0_PAD1,
        MUX_PA06D_SERCOM0_PAD2, MUX_PA07D_SERCOM0_PAD3
    };
    static const uint8_t upper[4] = {
        MUX_PA08C_SERCOM0_PAD0, MUX_PA09C_SERCOM0_PAD1,
        MUX_PA10C_SERCOM0_PAD2, MUX_PA11C_SERCOM0_PAD3
    };
    return pin == (uint8_t)(4u + pad) ? lower[pad] : upper[pad];
#endif
}

static bool selected(void *context)
{
    const mc_ne_spi_t *const spi = context;
    return (PORT_REGS->GROUP[0].PORT_IN &
            (UINT32_C(1) << spi->ss_pin)) == 0u;
}

static void set_ready(void *context, bool ready)
{
    const mc_ne_spi_t *const spi = context;
    const uint32_t bit = UINT32_C(1) << spi->board.ready_pin;
    if (ready) { PORT_REGS->GROUP[0].PORT_OUTSET = bit; }
    else { PORT_REGS->GROUP[0].PORT_OUTCLR = bit; }
}

static void stop(void *context)
{
    const mc_ne_spi_t *const spi = context;
    set_ready(context, false);
    MC_NE_SERCOM_REGS->SPI.SERCOM_INTENCLR = SERCOM_SPI_INTENCLR_Msk;
    MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA &= ~SERCOM_SPI_CTRLA_ENABLE_Msk;
    /* Disconnect output even when disable synchronization is stuck. */
    PORT_REGS->GROUP[0].PORT_DIRCLR = UINT32_C(1) << spi->miso_pin;
    PORT_REGS->GROUP[0].PORT_PINCFG[spi->miso_pin] = 0u;
}

static mcu_hal_status_t sync_wait(const mcu_hal_deadline_t *deadline,
                                  bool reset)
{
    for (;;) {
        bool expired = false;
        mcu_hal_status_t status;
        MC_NE_HOOK(MC_NE_HOOK_SYNC);
        if (MC_NE_SERCOM_REGS->SPI.SERCOM_SYNCBUSY == 0u &&
            (!reset || (MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA &
                        SERCOM_SPI_CTRLA_SWRST_Msk) == 0u)) {
            return MCU_HAL_OK;
        }
        status = mcu_hal_deadline_expired(deadline, &expired);
        if (status != MCU_HAL_OK) { return status; }
        if (expired) { return MCU_HAL_ETIMEOUT; }
    }
}

static mcu_hal_status_t wait_dre(const mcu_hal_deadline_t *deadline)
{
    for (;;) {
        bool expired = false;
        mcu_hal_status_t status;
        MC_NE_HOOK(MC_NE_HOOK_SYNC);
        if ((MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG & SERCOM_SPI_INTFLAG_DRE_Msk) != 0u) {
            return MCU_HAL_OK;
        }
        status = mcu_hal_deadline_expired(deadline, &expired);
        if (status != MCU_HAL_OK) { return status; }
        if (expired) { return MCU_HAL_ETIMEOUT; }
    }
}

static mcu_hal_status_t restart(void *context)
{
    mc_ne_spi_t *const spi = context;
    mcu_hal_deadline_t deadline;
    mcu_hal_status_t status;
    uint8_t pad;
    if (!s_ready || __get_PRIMASK() != 0u) { return MCU_HAL_ESTATE; }
    if (selected(spi)) { return MCU_HAL_EBUSY; }
    status = mcu_hal_deadline_start(&deadline, spi->board.operation_timeout_ticks);
    if (status != MCU_HAL_OK) { return status; }
    stop(spi);
    status = sync_wait(&deadline, false);
    if (status != MCU_HAL_OK) { goto fail; }
    /* Reset clears both hardware data buffers as well as sticky status. The
     * whole restart shares one clock deadline, not a deadline per register. */
    MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA = SERCOM_SPI_CTRLA_SWRST_Msk;
    MC_NE_HOOK(MC_NE_HOOK_RESET);
    status = sync_wait(&deadline, true);
    if (status != MCU_HAL_OK) { goto fail; }
    MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA =
        SERCOM_SPI_CTRLA_MODE_SPI_SLAVE | SERCOM_SPI_CTRLA_IBON_Msk |
        SERCOM_SPI_CTRLA_DOPO(spi->board.dopo) |
        SERCOM_SPI_CTRLA_DIPO(spi->board.dipo) |
        SERCOM_SPI_CTRLA_CPOL_IDLE_LOW | SERCOM_SPI_CTRLA_CPHA_LEADING_EDGE |
        SERCOM_SPI_CTRLA_DORD_MSB;
    MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLB = SERCOM_SPI_CTRLB_CHSIZE_8_BIT |
        SERCOM_SPI_CTRLB_RXEN_Msk | SERCOM_SPI_CTRLB_PLOADEN_Msk |
        SERCOM_SPI_CTRLB_SSDE_Msk;
    status = sync_wait(&deadline, false);
    if (status != MCU_HAL_OK) { goto fail; }
    MC_NE_CLEAR_STATUS(SERCOM_SPI_STATUS_BUFOVF_Msk);
    MC_NE_CLEAR_FLAGS(SERCOM_SPI_INTFLAG_ERROR_Msk |
                      SERCOM_SPI_INTFLAG_SSL_Msk | SERCOM_SPI_INTFLAG_TXC_Msk);
    if (selected(spi)) { status = MCU_HAL_EBUSY; goto fail; }
    for (pad = 0u; pad < 4u; ++pad) {
        const uint8_t pin = spi->board.pad_pin[pad];
        mux_pin(pin, pad_mux(pad, pin), pin != spi->miso_pin);
    }
    spi->observed_selection = false;
    spi->first_byte_written = false;
    spi->fault = 0u;
    MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA |= SERCOM_SPI_CTRLA_ENABLE_Msk;
    MC_NE_HOOK(MC_NE_HOOK_ENABLE);
    status = sync_wait(&deadline, false);
    if (status != MCU_HAL_OK) { goto fail; }
    status = wait_dre(&deadline);
    if (status != MCU_HAL_OK) { goto fail; }
    if (selected(spi)) { status = MCU_HAL_EBUSY; goto fail; }
    return MCU_HAL_OK;
fail:
    stop(spi);
    return status;
}

static bool rx_ready(void *context)
{
    (void)context;
    return (MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG & SERCOM_SPI_INTFLAG_RXC_Msk) != 0u;
}
static uint8_t read_byte(void *context)
{
    const uint8_t byte = (uint8_t)MC_NE_SERCOM_REGS->SPI.SERCOM_DATA;
    (void)context;
    MC_NE_HOOK(MC_NE_HOOK_READ);
    return byte;
}
static bool tx_ready(void *context)
{
    (void)context;
    return (MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG & SERCOM_SPI_INTFLAG_DRE_Msk) != 0u;
}
static void write_byte(void *context, uint8_t byte)
{
    mc_ne_spi_t *const spi = context;
    MC_NE_SERCOM_REGS->SPI.SERCOM_DATA = byte;
    MC_NE_HOOK(MC_NE_HOOK_WRITE);
    if (!spi->first_byte_written) {
        mcu_hal_deadline_t deadline;
        spi->first_byte_written = true;
        /* DATA acceptance alone does not prove preload reached the shift
         * register. With PLOADEN the first byte must release DRE while SS is
         * still high. The second byte may then occupy DATA until clocks start. */
        if (selected(spi) ||
            mcu_hal_deadline_start(&deadline, spi->board.operation_timeout_ticks) != MCU_HAL_OK ||
            wait_dre(&deadline) != MCU_HAL_OK || selected(spi)) {
            spi->fault |= MC_NE_FAULT_PRELOAD;
            stop(spi);
        }
    }
}
static uint32_t faults(void *context)
{
    mc_ne_spi_t *const spi = context;
    const uint8_t flags = MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG;
    const bool active = selected(context);
    if ((MC_NE_SERCOM_REGS->SPI.SERCOM_STATUS & SERCOM_SPI_STATUS_BUFOVF_Msk) != 0u) {
        spi->fault |= MC_NE_FAULT_OVERFLOW;
    }
    if ((flags & SERCOM_SPI_INTFLAG_ERROR_Msk) != 0u) {
        spi->fault |= MC_NE_FAULT_ERROR;
    }
    /* TXC marks SS rising in this device's client mode. A subsequent low with
     * TXC still set means a high gap was missed. SSL with no observed low means
     * a complete transaction happened between polls. Neither is a valid frame.
     * Do not clear flags here: transport must see them until SS-high restart. */
    if ((active && (flags & SERCOM_SPI_INTFLAG_TXC_Msk) != 0u) ||
        (!active && !spi->observed_selection &&
         (flags & SERCOM_SPI_INTFLAG_SSL_Msk) != 0u)) {
        spi->fault |= MC_NE_FAULT_BOUNDARY;
    }
    if (active) { spi->observed_selection = true; }
    return spi->fault;
}

mcu_hal_status_t mc_normal_extender_initialize(
    const mc_normal_extender_board_t *board, pe_spi_hw_t *hardware)
{
    static const uint8_t miso_pad[4] = {0u, 2u, 3u, 0u};
    static const uint8_t ss_pad[4] = {2u, 1u, 2u, 1u};
    pe_profile_t profile;
    mcu_hal_time_source_t clock_source = {now_ms, 1000u};
    mcu_hal_status_t status;
    uint32_t generator;
    uint8_t pad;
    if (hardware == NULL) { return MCU_HAL_EINVAL; }
    if (s_ready || mcu_hal_time_is_bound()) { return MCU_HAL_EBUSY; }
    status = mc_normal_extender_profile(board, &profile);
    if (status != MCU_HAL_OK) { return status; }
    /* Do not reprogram an unknown application clock. This image requires the
     * exact reset clock: OSC48M / 12, GCLK0 / 1, CPU / 1 = 4 MHz. */
    generator = GCLK_REGS->GCLK_GENCTRL[0];
    if ((generator & (GCLK_GENCTRL_SRC_Msk | GCLK_GENCTRL_GENEN_Msk |
                      GCLK_GENCTRL_DIVSEL_Msk)) !=
        (GCLK_GENCTRL_SRC_OSC48M | GCLK_GENCTRL_GENEN_Msk) ||
        (generator & GCLK_GENCTRL_DIV_Msk) > GCLK_GENCTRL_DIV(1u) ||
        MCLK_REGS->MCLK_CPUDIV != MCLK_CPUDIV_CPUDIV_DIV1 ||
        OSCCTRL_REGS->OSCCTRL_OSC48MDIV != OSCCTRL_OSC48MDIV_DIV_DIV12 ||
        __get_PRIMASK() != 0u || SysTick->CTRL != 0u) {
        return MCU_HAL_ESTATE;
    }
    s_spi.board = *board;
    s_spi.miso_pin = board->pad_pin[miso_pad[board->dopo]];
    s_spi.ss_pin = board->pad_pin[ss_pad[board->dopo]];
    /* READY is separately reviewed. Establish inactive latch before output. */
    PORT_REGS->GROUP[0].PORT_OUTCLR = UINT32_C(1) << board->ready_pin;
    PORT_REGS->GROUP[0].PORT_PINCFG[board->ready_pin] = 0u;
    PORT_REGS->GROUP[0].PORT_DIRSET = UINT32_C(1) << board->ready_pin;
    for (pad = 0u; pad < 4u; ++pad) {
        const uint8_t pin = board->pad_pin[pad];
        PORT_REGS->GROUP[0].PORT_DIRCLR = UINT32_C(1) << pin;
        PORT_REGS->GROUP[0].PORT_PINCFG[pin] = PORT_PINCFG_INEN_Msk;
    }
    /* Evaluation boot must establish time and safe resource configuration even
     * when the host powers up with CS low. The transport waits for CS high
     * before ever enabling/preloading SERCOM. Durable custom policy is kept. */
    if (!board->host_session && selected(&s_spi)) { return MCU_HAL_EBUSY; }
    s_milliseconds = 0u;
    if (SysTick_Config(PIC32CM_MC_CORE_CLOCK_HZ / 1000u) != 0u) {
        return MCU_HAL_ESTATE;
    }
    status = mcu_hal_time_bind(&clock_source);
    if (status != MCU_HAL_OK) { SysTick->CTRL = 0u; return status; }
    MCLK_REGS->MCLK_APBCMASK |= MC_NE_SERCOM_APBC_MASK;
    GCLK_REGS->GCLK_PCHCTRL[MC_NE_SERCOM_CLOCK_ID] =
        GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN_Msk;
    if ((board->capabilities & PE_CAP_PWM) != 0u) {
        MCLK_REGS->MCLK_APBCMASK |= MCLK_APBCMASK_TCC0_Msk;
        GCLK_REGS->GCLK_PCHCTRL[TCC0_GCLK_ID] =
            GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN_Msk;
        mc_hal_pwm_route(false, true, false);
    }
    if ((board->capabilities & PE_CAP_ADC) != 0u) {
        MCLK_REGS->MCLK_APBCMASK |= MCLK_APBCMASK_ADC0_Msk;
        GCLK_REGS->GCLK_PCHCTRL[ADC0_GCLK_ID] =
            GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN_Msk;
        mux_pin(2u, MUX_PA02B_ADC0_AIN0, false);
    }
    s_ready =
        (GCLK_REGS->GCLK_PCHCTRL[MC_NE_SERCOM_CLOCK_ID] & GCLK_PCHCTRL_CHEN_Msk) != 0u &&
        ((board->capabilities & PE_CAP_PWM) == 0u ||
         (GCLK_REGS->GCLK_PCHCTRL[TCC0_GCLK_ID] & GCLK_PCHCTRL_CHEN_Msk) != 0u) &&
        ((board->capabilities & PE_CAP_ADC) == 0u ||
         (GCLK_REGS->GCLK_PCHCTRL[ADC0_GCLK_ID] & GCLK_PCHCTRL_CHEN_Msk) != 0u);
    if (!s_ready) {
        SysTick->CTRL = 0u;
        mcu_hal_time_unbind();
        return MCU_HAL_ESTATE;
    }
    hardware->context = &s_spi;
    hardware->selected = selected;
    hardware->rx_ready = rx_ready;
    hardware->read_byte = read_byte;
    hardware->tx_ready = tx_ready;
    hardware->write_byte = write_byte;
    hardware->faults = faults;
    hardware->restart = restart;
    hardware->stop = stop;
    hardware->set_ready = set_ready;
    return MCU_HAL_OK;
}
