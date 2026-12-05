#include <string.h>
#include "mc_board.h"
#include "mc_normal_extender.h"

const mc_normal_extender_board_t mc_normal_extender_unresolved_board = {0};

/* Select exactly one provider at compile time. MinGW/COFF weak definitions
 * do not reliably satisfy this external reference; no weak override is needed. */
#if defined(MC_NORMAL_EXTENDER_EV15N46A) && defined(MC_NORMAL_EXTENDER_EXTERNAL_BOARD)
#error "Select only one normal extender board provider"
#endif
#if !defined(MC_NORMAL_EXTENDER_EV15N46A) && !defined(MC_NORMAL_EXTENDER_EXTERNAL_BOARD)
const mc_normal_extender_board_t *mc_normal_extender_board(void)
{
    return &mc_normal_extender_unresolved_board;
}
#endif

mcu_hal_status_t mc_normal_extender_profile(
    const mc_normal_extender_board_t *board, pe_profile_t *profile)
{
    /* DS60001638E 31.7.1 DOPO: {MISO, SCK, SS}. */
    static const uint8_t pinout[4][3] = {
        {0u, 1u, 2u}, {2u, 3u, 1u}, {3u, 1u, 2u}, {0u, 3u, 1u}
    };
    uint8_t pad;
    if (board == NULL || profile == NULL) { return MCU_HAL_EINVAL; }
    if (!board->reviewed || (!board->host_session && board->fresh_session == NULL)) {
        return MCU_HAL_ESTATE;
    }
    if (board->host_session && board->fresh_session != NULL) { return MCU_HAL_EINVAL; }
    if (board->dopo > 3u || board->dipo > 3u ||
        (board->ready_pin != 18u && board->ready_pin != 20u &&
         board->ready_pin != 21u) ||
        (board->capabilities & ~(PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC)) != 0u ||
        !mcu_hal_timeout_is_valid(board->lease_ticks) ||
        !mcu_hal_timeout_is_valid(board->operation_timeout_ticks) ||
        board->operation_timeout_ticks >= board->lease_ticks) {
        return MCU_HAL_EINVAL;
    }
    for (pad = 0u; pad < 4u; ++pad) {
#ifdef MC_NORMAL_EXTENDER_EV15N46A
        if (board->pad_pin[pad] != (uint8_t)(16u + pad)) {
            return MCU_HAL_ENOTSUP;
        }
#else
        if (board->pad_pin[pad] != (uint8_t)(4u + pad) &&
            board->pad_pin[pad] != (uint8_t)(8u + pad)) {
            return MCU_HAL_ENOTSUP;
        }
        if ((board->capabilities & PE_CAP_PWM) != 0u &&
            board->pad_pin[pad] == 8u) { return MCU_HAL_EINVAL; }
#endif
        if (board->pad_pin[pad] == board->ready_pin ||
            ((board->capabilities & PE_CAP_GPIO) != 0u &&
             board->pad_pin[pad] == PIC32CM_MC_GPIO_STATUS_PIN)) {
            return MCU_HAL_EINVAL;
        }
    }
    if ((board->capabilities & PE_CAP_GPIO) != 0u &&
        board->ready_pin == PIC32CM_MC_GPIO_STATUS_PIN) { return MCU_HAL_EINVAL; }
    for (pad = 0u; pad < 3u; ++pad) {
        if (board->dipo == pinout[board->dopo][pad]) {
            return MCU_HAL_EINVAL;
        }
    }
    if (((board->capabilities & PE_CAP_GPIO) != 0u &&
         (unsigned)board->gpio_drive > MCU_HAL_GPIO_OPEN_DRAIN) ||
        ((board->capabilities & PE_CAP_PWM) != 0u &&
         (board->pwm_frequency_hz == 0u ||
          (unsigned)board->pwm_polarity > MCU_HAL_PWM_POLARITY_ACTIVE_LOW ||
          (unsigned)board->pwm_stop_state > MCU_HAL_PWM_STOP_HIGH_IMPEDANCE)) ||
        ((board->capabilities & PE_CAP_ADC) != 0u &&
         (board->adc_vddana_uv < UINT32_C(2700000) ||
          board->adc_vddana_uv > UINT32_C(5500000)))) {
        return MCU_HAL_EINVAL;
    }
    memset(profile, 0, sizeof(*profile));
    profile->capabilities = board->capabilities;
    profile->lease_ticks = board->lease_ticks;
    profile->gpio_pin = PIC32CM_MC_GPIO_STATUS;
    profile->gpio_safe_level = board->gpio_safe_level;
    profile->gpio_config.direction = MCU_HAL_GPIO_OUTPUT;
    profile->gpio_config.drive = board->gpio_drive;
    profile->gpio_config.initial_level = board->gpio_safe_level;
    profile->pwm_config.frequency_hz = board->pwm_frequency_hz;
    profile->pwm_config.alignment = MCU_HAL_PWM_ALIGNMENT_EDGE;
    profile->pwm_config.polarity = board->pwm_polarity;
    profile->pwm_config.stop_state = board->pwm_stop_state;
    profile->pwm_config.timeout_ticks = board->operation_timeout_ticks;
    profile->adc_channel = PIC32CM_MC_ADC_CHANNEL;
    profile->adc_full_scale = 4095u;
    /* Match native HAL's existing INTERNAL token for INTVCC2. Electrically,
     * this is VDDANA, not an independent calibrated bandgap reference. */
    profile->adc_config.reference = MCU_HAL_ADC_REF_INTERNAL;
    profile->adc_config.reference_uv = board->adc_vddana_uv;
    profile->adc_config.timeout_ticks = board->operation_timeout_ticks;
    return MCU_HAL_OK;
}
