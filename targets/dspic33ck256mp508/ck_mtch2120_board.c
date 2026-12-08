#include "ck_normal_extender.h"
#include "ck_mtch2120_i2c.h"
#include "touch/pe_mtch2120.h"

#if !defined(CK_NORMAL_EXTENDER_DM330030) || !defined(CK_MTCH2120_TOUCH)
#error "External MTCH image requires CK_NORMAL_EXTENDER_DM330030 and CK_MTCH2120_TOUCH"
#endif

static mtch2120_t controller;
static ck_mtch2120_i2c_t i2c;
static pe_mtch2120_t adapter;
static mcu_hal_touch_t touch;

static mcu_hal_status_t initialize_touch(mcu_hal_touch_t **out)
{
    mtch2120_transport_t transport;
    const mtch2120_profile_t profile = {
        0x20, 0x000f, 1000, 1500, 2
    };
    mcu_hal_status_t status;
    if (!out) return MCU_HAL_EINVAL;
    *out = NULL;
    status = ck_mtch2120_i2c_initialize(&i2c, UINT32_C(500000), &transport);
    if (status != MCU_HAL_OK) return status;
    if (mtch2120_init(&controller, &transport, &profile) != MTCH2120_OK)
        return MCU_HAL_ESTATE;
    status = pe_mtch2120_bind(&touch, &adapter, &controller, UINT32_C(1500000));
    if (status == MCU_HAL_OK) *out = &touch;
    return status;
}

/* Separate image, same normal Extender SPI/GPIO/PWM/ADC routing. External
 * MTCH2120 uses default I2C1 on DM330030 J1-15/RB8 and J1-24/RB9.
 * No native touch electrode shares these pins in this composition.
 */
static const ck_normal_extender_board_t board = {
    .authority = "DM330030 Rev2 DS50002859A; MTCH2120 DS40002613E; EV64Z42A DS50003775B",
    .routing_reviewed = true, .timing_reviewed = false,
    .resources_reviewed = true, .evaluation_timing = true, .host_session = true,
    .sck_rp = 72u, .mosi_rp = 70u, .miso_rp = 71u,
    .ss_rp = 66u, .ready_rp = 73u,
    .max_sck_hz = 1000u, .max_poll_us = 500u,
    .min_ss_high_us = 2000u, .min_ss_setup_us = 2000u,
    .profile = {
        .capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC | PE_CAP_TOUCH,
        .lease_ticks = UINT32_C(5000000),
        .gpio_pin = CK_GPIO_STATUS,
        .gpio_config = {.direction = MCU_HAL_GPIO_OUTPUT,
                        .drive = MCU_HAL_GPIO_PUSH_PULL, .initial_level = false},
        .gpio_safe_level = false,
        .pwm_instance = 0, .pwm_channel = 0,
        .pwm_config = {.frequency_hz = 1000u, .duty_ppm = 500000u,
            .alignment = MCU_HAL_PWM_ALIGNMENT_EDGE,
            .polarity = MCU_HAL_PWM_POLARITY_ACTIVE_HIGH,
            .stop_state = MCU_HAL_PWM_STOP_HIGH_IMPEDANCE, .timeout_ticks = 100000u},
        .adc_instance = 0, .adc_channel = 0,
        .adc_config = {.reference = MCU_HAL_ADC_REF_VDD,
            .reference_uv = 3300000u, .timeout_ticks = 100000u},
        .adc_full_scale = 4095u,
        .touch = NULL
    },
    .next_session = NULL,
    .initialize_touch = initialize_touch
};

const ck_normal_extender_board_t *ck_normal_extender_board(void)
{
    return &board;
}
