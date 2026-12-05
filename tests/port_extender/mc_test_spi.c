#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <xc.h>
#include "../../targets/pic32cm1216mc00048/mc_normal_extender.h"

mc_mock_sercom_t mc_mock_sercom, mc_mock_sercom1;
#ifdef MC_NORMAL_EXTENDER_EV15N46A
#define TEST_SS_PIN 17u
#define TEST_MISO_PIN 16u
#define TEST_READY_PIN 21u
#else
#define TEST_SS_PIN 6u
#define TEST_MISO_PIN 4u
#define TEST_READY_PIN 20u
#endif
mc_mock_port_t mc_mock_port;
mc_mock_gclk_t mc_mock_gclk;
mc_mock_mclk_t mc_mock_mclk;
mc_mock_osc_t mc_mock_osc;
mc_mock_systick_t mc_mock_systick;
uint32_t mc_mock_primask;
static bool hold_reset, hold_enable, lower_ss_on_enable, hold_preload, preload_pending;
static unsigned tx_writes;
static unsigned ticks, pwm_safe_calls;

void mc_hal_pwm_route(bool peripheral, bool high_z, bool level)
{
    assert(!peripheral && high_z && !level);
    ++pwm_safe_calls;
}
void mc_ne_mock_hook(unsigned event)
{
    switch (event) {
    case 1u:
        if ((SysTick->CTRL & 1u) != 0u) { ++ticks; SysTick_Handler(); }
        if (preload_pending && !hold_preload) {
            MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG |= SERCOM_SPI_INTFLAG_DRE_Msk;
            preload_pending = false;
        }
        break;
    case 2u:
        if (!hold_reset) {
            memset(MC_NE_SERCOM_REGS, 0, sizeof(*MC_NE_SERCOM_REGS));
        }
        break;
    case 3u:
        tx_writes = 0u; preload_pending = false;
        MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG = SERCOM_SPI_INTFLAG_DRE_Msk;
        if (hold_enable) { MC_NE_SERCOM_REGS->SPI.SERCOM_SYNCBUSY = 2u; }
        if (lower_ss_on_enable) { PORT_REGS->GROUP[0].PORT_IN &= ~(UINT32_C(1) << TEST_SS_PIN); }
        break;
    case 4u:
        if (tx_writes++ == 0u) { preload_pending = true; }
        MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG &= (uint8_t)~SERCOM_SPI_INTFLAG_DRE_Msk;
        break;
    case 5u:
        MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG &= (uint8_t)~SERCOM_SPI_INTFLAG_RXC_Msk;
        break;
    default: assert(false);
    }
}
static mcu_hal_status_t test_session(uint32_t *session)
{
    *session = 123u; /* test fixture only, never linked to real image */
    return MCU_HAL_OK;
}
static mc_normal_extender_board_t fixture(void)
{
#ifdef MC_NORMAL_EXTENDER_EV15N46A
    return *mc_normal_extender_board();
#else
    const mc_normal_extender_board_t board = {
        .reviewed = true, .pad_pin = {4u, 5u, 6u, 7u},
        .dopo = 0u, .dipo = 3u, .ready_pin = 20u,
        .capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC,
        .lease_ticks = 100u, .operation_timeout_ticks = 10u,
        .gpio_safe_level = false, .gpio_drive = MCU_HAL_GPIO_PUSH_PULL,
        .pwm_frequency_hz = 1000u, .pwm_polarity = MCU_HAL_PWM_POLARITY_ACTIVE_HIGH,
        .pwm_stop_state = MCU_HAL_PWM_STOP_HIGH_IMPEDANCE,
        .adc_vddana_uv = 3300000u, .fresh_session = test_session
    };
    return board;
#endif
}
static void ss(bool active)
{
    if (active) { PORT_REGS->GROUP[0].PORT_IN &= ~(UINT32_C(1) << TEST_SS_PIN); }
    else { PORT_REGS->GROUP[0].PORT_IN |= UINT32_C(1) << TEST_SS_PIN; }
}

int main(void)
{
    mc_normal_extender_board_t board = fixture(), invalid;
    pe_profile_t profile;
    pe_spi_hw_t hw;
    mcu_hal_tick_t now;
    unsigned before;
    assert(mc_normal_extender_profile(NULL, &profile) == MCU_HAL_EINVAL);
    assert(mc_normal_extender_profile(&board, NULL) == MCU_HAL_EINVAL);
#ifndef MC_NORMAL_EXTENDER_EV15N46A
    assert(mc_normal_extender_board() == &mc_normal_extender_unresolved_board);
#endif
    assert(mc_normal_extender_initialize(&mc_normal_extender_unresolved_board, &hw) == MCU_HAL_ESTATE);
    assert(SysTick->CTRL == 0u && MCLK_REGS->MCLK_APBCMASK == 0u);
    assert(PORT_REGS->GROUP[0].PORT_DIRSET == 0u);
    assert(mc_normal_extender_profile(&board, &profile) == MCU_HAL_OK);
    assert(profile.gpio_pin == PIC32CM_MC_GPIO_STATUS && profile.adc_full_scale == 4095u);
    assert(profile.pwm_instance == 0u && profile.pwm_channel == 0u);
    assert(profile.adc_config.reference == MCU_HAL_ADC_REF_INTERNAL);
    invalid = board; invalid.dipo = board.dopo == 3u ? 0u : 2u;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.pad_pin[0] = 8u;
#ifdef MC_NORMAL_EXTENDER_EV15N46A
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_ENOTSUP);
    invalid = board; invalid.ready_pin = 20u; /* GPIO collision */
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.ready_pin = 18u; /* MOSI collision */
#endif
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.pad_pin[1] = 13u;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_ENOTSUP);
    invalid = board; invalid.ready_pin = 19u;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.adc_vddana_uv = 0u;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.host_session = false; invalid.fresh_session = NULL;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_ESTATE);
    invalid = board; invalid.host_session = true; invalid.fresh_session = NULL;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_OK);
    invalid.fresh_session = test_session;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.operation_timeout_ticks = 0u;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.operation_timeout_ticks = invalid.lease_ticks;
    assert(mc_normal_extender_initialize(&invalid, &hw) == MCU_HAL_EINVAL);
    assert(SysTick->CTRL == 0u && PORT_REGS->GROUP[0].PORT_DIRSET == 0u);
    invalid.operation_timeout_ticks++;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);
    invalid = board; invalid.gpio_drive = (mcu_hal_gpio_drive_t)-1;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_EINVAL);

    /* Every DOPO combination needs its unique unused input PAD. */
    for (unsigned d = 0u; d < 4u; ++d) {
        static const uint8_t input_pad[4] = {3u, 0u, 0u, 2u};
        invalid = board; invalid.dopo = (uint8_t)d; invalid.dipo = input_pad[d];
        assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_OK);
    }
#ifndef MC_NORMAL_EXTENDER_EV15N46A
    invalid = board; invalid.capabilities = 0u; invalid.pad_pin[0] = 8u;
    assert(mc_normal_extender_profile(&invalid, &profile) == MCU_HAL_OK);
#endif

    /* Reject unknown clocks and disabled IRQs, rather than inventing time. */
    assert(mc_normal_extender_initialize(&board, &hw) == MCU_HAL_ESTATE);
    GCLK_REGS->GCLK_GENCTRL[0] = GCLK_GENCTRL_SRC_OSC48M | GCLK_GENCTRL_GENEN_Msk;
    MCLK_REGS->MCLK_CPUDIV = 1u; OSCCTRL_REGS->OSCCTRL_OSC48MDIV = 11u;
    mc_mock_primask = 1u;
    assert(mc_normal_extender_initialize(&board, &hw) == MCU_HAL_ESTATE);
    mc_mock_primask = 0u;
    ss(true);
#ifdef MC_NORMAL_EXTENDER_EV15N46A
    assert(mc_normal_extender_initialize(&board, &hw) == MCU_HAL_OK);
    assert(mc_normal_extender_platform_ready());
    assert(hw.selected(hw.context) && hw.restart(hw.context) == MCU_HAL_EBUSY);
    assert(PORT_REGS->GROUP[0].PORT_OUTCLR == (UINT32_C(1) << TEST_READY_PIN));
    assert(MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA == 0u);
    ss(false);
#else
    assert(mc_normal_extender_initialize(&board, &hw) == MCU_HAL_EBUSY);
    ss(false);
    assert(mc_normal_extender_initialize(&board, &hw) == MCU_HAL_OK);
#endif
    assert(mc_normal_extender_initialize(&board, &hw) == MCU_HAL_EBUSY);
    assert(mc_normal_extender_platform_ready());
    assert(pwm_safe_calls == 1u && SysTick->LOAD == 3999u);
    assert(mcu_hal_time_resolution_us() == 1000u);
    assert(mcu_hal_time_now(&now) == MCU_HAL_OK && now == 0u);
    SysTick_Handler();
    assert(mcu_hal_time_now(&now) == MCU_HAL_OK && now == 1u);
    /* Original master CS PA15 remains untouched. */
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[15] == 0u);
    assert(hw.restart(hw.context) == MCU_HAL_OK);
    assert(MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA ==
           (SERCOM_SPI_CTRLA_MODE_SPI_SLAVE | SERCOM_SPI_CTRLA_IBON_Msk |
            SERCOM_SPI_CTRLA_DIPO(board.dipo) | SERCOM_SPI_CTRLA_DOPO(board.dopo) |
            SERCOM_SPI_CTRLA_ENABLE_Msk));
    assert(MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLB ==
           (SERCOM_SPI_CTRLB_RXEN_Msk | SERCOM_SPI_CTRLB_PLOADEN_Msk |
            SERCOM_SPI_CTRLB_SSDE_Msk));
    assert(MC_NE_SERCOM_REGS->SPI.SERCOM_INTENCLR == 0u); /* reset discarded it */
#ifdef MC_NORMAL_EXTENDER_EV15N46A
    assert(PORT_REGS->GROUP[0].PORT_PMUX[8] == 0x22u);
    assert(PORT_REGS->GROUP[0].PORT_PMUX[9] == 0x22u);
    assert(SERCOM0_REGS->SPI.SERCOM_CTRLA == 0u);
    assert((MCLK_REGS->MCLK_APBCMASK & MCLK_APBCMASK_SERCOM0_Msk) == 0u);
    assert(board.lease_ticks == 5000u && board.host_session);
#else
    assert(PORT_REGS->GROUP[0].PORT_PMUX[2] == 0x33u);
    assert(SERCOM1_REGS->SPI.SERCOM_CTRLA == 0u);
    assert((MCLK_REGS->MCLK_APBCMASK & MCLK_APBCMASK_SERCOM1_Msk) == 0u);
#endif
    /* GPIO direction output has only been requested for READY, not MISO:
     * PMUX carries SERCOM direction per DS60001638E 27.6.1 Fig 27-3. */
    assert(PORT_REGS->GROUP[0].PORT_DIRSET == (UINT32_C(1) << TEST_READY_PIN));
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[TEST_MISO_PIN] == PORT_PINCFG_PMUXEN_Msk);
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[TEST_SS_PIN] ==
           (PORT_PINCFG_PMUXEN_Msk | PORT_PINCFG_INEN_Msk));
    hw.set_ready(hw.context, true);
    assert(PORT_REGS->GROUP[0].PORT_OUTSET == (UINT32_C(1) << TEST_READY_PIN));
    hw.set_ready(hw.context, false);
    assert(PORT_REGS->GROUP[0].PORT_OUTCLR == (UINT32_C(1) << TEST_READY_PIN));
    assert(hw.tx_ready(hw.context));
    hw.write_byte(hw.context, 0xa5u);
    assert(MC_NE_SERCOM_REGS->SPI.SERCOM_DATA == 0xa5u && hw.tx_ready(hw.context));
    hw.write_byte(hw.context, 0x42u);
    assert(MC_NE_SERCOM_REGS->SPI.SERCOM_DATA == 0x42u && !hw.tx_ready(hw.context));
    MC_NE_SERCOM_REGS->SPI.SERCOM_DATA = 0x5au;
    MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG |= SERCOM_SPI_INTFLAG_RXC_Msk;
    assert(hw.rx_ready(hw.context));
    assert(hw.read_byte(hw.context) == 0x5au && !hw.rx_ready(hw.context));
    ss(true); MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG |= SERCOM_SPI_INTFLAG_SSL_Msk;
    assert(hw.selected(hw.context) && hw.faults(hw.context) == 0u);
    assert(hw.restart(hw.context) == MCU_HAL_EBUSY);
    ss(false); MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG |= SERCOM_SPI_INTFLAG_TXC_Msk;
    assert(hw.faults(hw.context) == 0u); /* normal observed frame end */
    ss(true);
    assert(hw.faults(hw.context) != 0u); /* missed high gap */
    ss(false); assert(hw.restart(hw.context) == MCU_HAL_OK);
    MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG |= SERCOM_SPI_INTFLAG_SSL_Msk;
    assert(hw.faults(hw.context) != 0u); /* whole CS pulse missed */
    assert(hw.restart(hw.context) == MCU_HAL_OK);
    MC_NE_SERCOM_REGS->SPI.SERCOM_STATUS = SERCOM_SPI_STATUS_BUFOVF_Msk;
    assert(hw.faults(hw.context) != 0u);
    MC_NE_SERCOM_REGS->SPI.SERCOM_STATUS = 0u;
    assert(hw.faults(hw.context) != 0u); /* latched until restart */
    assert(hw.restart(hw.context) == MCU_HAL_OK);
    assert(hw.faults(hw.context) == 0u);
    MC_NE_SERCOM_REGS->SPI.SERCOM_INTFLAG |= SERCOM_SPI_INTFLAG_ERROR_Msk;
    assert(hw.faults(hw.context) != 0u);
    assert(hw.restart(hw.context) == MCU_HAL_OK);
    mc_mock_primask = 1u;
    assert(hw.restart(hw.context) == MCU_HAL_ESTATE);
    mc_mock_primask = 0u;

    hold_reset = true; before = ticks;
    assert(hw.restart(hw.context) == MCU_HAL_ETIMEOUT);
    assert(ticks - before >= board.operation_timeout_ticks);
    assert(ticks - before <= board.operation_timeout_ticks + 1u);
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[TEST_MISO_PIN] == 0u);
    assert((MC_NE_SERCOM_REGS->SPI.SERCOM_CTRLA & SERCOM_SPI_CTRLA_ENABLE_Msk) == 0u);
    hold_reset = false;
    assert(hw.restart(hw.context) == MCU_HAL_OK);
    hold_enable = true; before = ticks;
    assert(hw.restart(hw.context) == MCU_HAL_ETIMEOUT);
    assert(ticks - before == board.operation_timeout_ticks);
    hold_enable = false; MC_NE_SERCOM_REGS->SPI.SERCOM_SYNCBUSY = 0u;
    lower_ss_on_enable = true;
    assert(hw.restart(hw.context) == MCU_HAL_EBUSY);
    lower_ss_on_enable = false; ss(false);
    assert(hw.restart(hw.context) == MCU_HAL_OK);
    hold_preload = true;
    hw.write_byte(hw.context, 0xa5u);
    assert(hw.faults(hw.context) != 0u);
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[TEST_MISO_PIN] == 0u);
    hold_preload = false; preload_pending = false;
    assert(hw.restart(hw.context) == MCU_HAL_OK);
    hw.stop(hw.context);
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[TEST_MISO_PIN] == 0u);
    assert(PORT_REGS->GROUP[0].PORT_OUTCLR == (UINT32_C(1) << TEST_READY_PIN));
    assert(MC_NE_SERCOM_REGS->SPI.SERCOM_INTENCLR == SERCOM_SPI_INTENCLR_Msk);
    puts("MC normal-extender exact-register model: PASS (not HIL)");
    return 0;
}
