#include "ak_normal_extender.h"

/* EV74H48A Rev 5 + EV02G02A Rev 4. Schematic authority and Windows wiring:
 * docs/evaluation/AK_EV74H48A_EV02G02A_JA.md. Static review, NOT HIL PASS.
 * These pins avoid QSPI, mikroBUS I2C pull-ups and the PKOB4 programming pair.
 */
const ak_normal_extender_board_t ak_normal_extender_board = {
    .reviewed = true,
    .ss_rp = 19u, .sck_rp = 20u, .sdi_rp = 26u, .sdo_rp = 25u,
    .ready_rp = 18u, .gpio_rp = 36u, .pwm_rp = 37u, .spi_mode = 0u,
    .profile = {
        .capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC,
        .lease_ticks = 2500000u, /* 5 seconds at 2 us/tick */
        .gpio_pin = AK_NORMAL_EXTENDER_GPIO_TOKEN,
        .gpio_config = { .direction = MCU_HAL_GPIO_OUTPUT,
            .drive = MCU_HAL_GPIO_PUSH_PULL, .initial_level = false },
        .gpio_safe_level = false,
        .pwm_instance = 0u, .pwm_channel = 0u,
        .pwm_config = { .frequency_hz = 1000u, .duty_ppm = 0u,
            .alignment = MCU_HAL_PWM_ALIGNMENT_EDGE,
            .polarity = MCU_HAL_PWM_POLARITY_ACTIVE_HIGH,
            .stop_state = MCU_HAL_PWM_STOP_INACTIVE, .timeout_ticks = 25000u },
        .adc_instance = 0u, .adc_channel = 0u,
        .adc_full_scale = 4095u,
        /* Nominal AVDD; calibrate against the measured rail for voltage work. */
        .adc_config = { .reference = MCU_HAL_ADC_REF_VDD,
            .reference_uv = 3300000u, .timeout_ticks = 25000u }
    }
};
