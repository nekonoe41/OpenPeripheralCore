#include <stddef.h>
#include "ck_normal_extender.h"

#if defined(CK_NORMAL_EXTENDER_DM330030)
/* Official DM330030 Rev.2.0 routing: DS50002859A tables A-1/A-2 pp17-19,
 * schematics A-1/A-2/A-3/A-4 pp20-23. Read ck_dm330030_eval_ja.md first.
 * Empty mikroBUS sockets. 3.3 V logic. High-impedance bench probes only.
 * Timing values are initial evaluation constraints, not measured HIL ratings.
 */
static const ck_normal_extender_board_t dm330030 = {
    .authority = "Microchip DM330030 Rev.2.0; DS50002859A pp17-23; ck_dm330030_eval_ja.md",
    .routing_reviewed = true,
    .timing_reviewed = false,
    .resources_reviewed = true,
    .evaluation_timing = true,
    .host_session = true,
    .sck_rp = 72u,   /* RD8, J2-33 */
    .mosi_rp = 70u,  /* RD6, J2-37 */
    .miso_rp = 71u,  /* RD7, J2-35 */
    .ss_rp = 66u,    /* RD2, J2-45 */
    .ready_rp = 73u, /* RD9, J2-31 */
    .max_sck_hz = 1000u,
    .max_poll_us = 500u,
    .min_ss_high_us = 2000u,
    .min_ss_setup_us = 2000u,
    .profile = {
        .capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC,
        .lease_ticks = UINT32_C(5000000),
        .gpio_pin = CK_GPIO_STATUS,
        .gpio_config = {
            .direction = MCU_HAL_GPIO_OUTPUT,
            .drive = MCU_HAL_GPIO_PUSH_PULL,
            .initial_level = false
        },
        .gpio_safe_level = false,
        .pwm_instance = 0u,
        .pwm_channel = 0u,
        .pwm_config = {
            .frequency_hz = 1000u,
            .duty_ppm = 500000u,
            .alignment = MCU_HAL_PWM_ALIGNMENT_EDGE,
            .polarity = MCU_HAL_PWM_POLARITY_ACTIVE_HIGH,
            .stop_state = MCU_HAL_PWM_STOP_HIGH_IMPEDANCE,
            .timeout_ticks = 100000u
        },
        .adc_instance = 0u,
        .adc_channel = 0u,
        .adc_config = {
            .reference = MCU_HAL_ADC_REF_VDD,
            .reference_uv = 3300000u,
            .timeout_ticks = 100000u
        },
        .adc_full_scale = 4095u
    },
    .next_session = NULL
};
#endif

const ck_normal_extender_board_t *ck_normal_extender_board(void)
{
#if defined(CK_NORMAL_EXTENDER_DM330030)
    return &dm330030;
#else
    /* The unresolved generic image remains fail-closed. */
    return NULL;
#endif
}
