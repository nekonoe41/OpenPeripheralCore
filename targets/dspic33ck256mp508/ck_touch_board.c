#include <stddef.h>
#include "ck_normal_extender.h"
#include "ck_touch_provider.h"

/* Separate bench image: DM330030 Rev2.0 with official QT7 and optional QT1 SC
 * electrodes. No ordinary ADC capability. Pins and loads are in ck*.json. */
static const ck_normal_extender_board_t board = {
    .authority = "DM330030 Rev2.0 DS50002859A; QT7/QT1 SC; ck-native-touch manifests",
    .routing_reviewed = true, .resources_reviewed = true,
    .timing_reviewed = false, .evaluation_timing = true, .host_session = true,
    .sck_rp = 72u, .mosi_rp = 70u, .miso_rp = 71u,
    .ss_rp = 66u, .ready_rp = 73u,
    .max_sck_hz = 1000u, .max_poll_us = 500u,
    .min_ss_high_us = 2000u, .min_ss_setup_us = 2000u,
    .profile = {
        .capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_TOUCH,
        .lease_ticks = UINT32_C(5000000),
        .gpio_pin = CK_GPIO_STATUS,
        .gpio_config = {
            .direction = MCU_HAL_GPIO_OUTPUT, .drive = MCU_HAL_GPIO_PUSH_PULL,
            .initial_level = false
        },
        .gpio_safe_level = false,
        .pwm_instance = 0u, .pwm_channel = 0u,
        .pwm_config = {
            .frequency_hz = 1000u, .duty_ppm = 500000u,
            .alignment = MCU_HAL_PWM_ALIGNMENT_EDGE,
            .polarity = MCU_HAL_PWM_POLARITY_ACTIVE_HIGH,
            .stop_state = MCU_HAL_PWM_STOP_HIGH_IMPEDANCE,
            .timeout_ticks = 100000u
        },
        .touch = NULL
    },
    .next_session = NULL,
    .initialize_touch = ck_touch_initialize
};

const ck_normal_extender_board_t *ck_normal_extender_board(void) { return &board; }
