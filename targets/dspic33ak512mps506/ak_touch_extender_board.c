#include "ak_touch_extender.h"

/* EV17P63A J100: SCK13, MOSI11, MISO12, SS14, READY16, GPIO18, PWM38.
 * RD2 uses SCCP1 OCM1 (PPS39), NOT its alternate HRPWM1H function.
 * Static schematic review; electrical/scan timing qualification remains HIL. */
const ak_touch_extender_board_t ak_touch_extender_board = {
    .reviewed = true,
    .ss_rp = 11u, .sck_rp = 55u, .sdi_rp = 39u, .sdo_rp = 40u,
    .ready_rp = 56u, .gpio_rp = 41u, .pwm_rp = 51u, .spi_mode = 0u,
    .profile = {
        .capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_TOUCH,
        .lease_ticks = 2500000u,
        .gpio_pin = AK_TOUCH_EXTENDER_GPIO_TOKEN,
        .gpio_config = { .direction = MCU_HAL_GPIO_OUTPUT,
            .drive = MCU_HAL_GPIO_PUSH_PULL, .initial_level = false },
        .gpio_safe_level = false,
        .pwm_instance = 0u, .pwm_channel = 0u,
        .pwm_config = { .frequency_hz = 1000u, .duty_ppm = 0u,
            .alignment = MCU_HAL_PWM_ALIGNMENT_EDGE,
            .polarity = MCU_HAL_PWM_POLARITY_ACTIVE_HIGH,
            .stop_state = MCU_HAL_PWM_STOP_INACTIVE, .timeout_ticks = 25000u },
        .touch = &ak_touch_provider
    }
};
