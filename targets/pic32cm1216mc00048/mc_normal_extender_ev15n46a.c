#include "mc_normal_extender.h"

#ifndef MC_NORMAL_EXTENDER_EV15N46A
#error "EV15N46A requires its matching register and GPIO composition"
#endif

/* Microchip DS70005440A, Tables 4-1/4-2/4-10 and schematics pp.30/32/35/36.
 * EXT1/J200: SS 15, MOSI 16, MISO 17, SCK 18, READY 6, GPIO 5.
 * PWM: EXT2/J201 pin3. ADC input: J700 pin1 (DAC-OUT marking).
 * J102 pins2-3 =3.3V; J101 fitted. No shields/PDEC/DGI traffic.
 * Host-reserved session is an evaluation replay boundary, not authentication.
 */
static const mc_normal_extender_board_t ev15n46a = {
    .reviewed = true,
    .host_session = true,
    .pad_pin = {16u, 17u, 18u, 19u},
    .dopo = 3u, .dipo = 2u, .ready_pin = 21u,
    .capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC,
    .lease_ticks = 5000u, .operation_timeout_ticks = 20u,
    .gpio_safe_level = false, .gpio_drive = MCU_HAL_GPIO_PUSH_PULL,
    .pwm_frequency_hz = 1000u,
    .pwm_polarity = MCU_HAL_PWM_POLARITY_ACTIVE_HIGH,
    .pwm_stop_state = MCU_HAL_PWM_STOP_HIGH_IMPEDANCE,
    .adc_vddana_uv = UINT32_C(3300000),
    .fresh_session = NULL
};

const mc_normal_extender_board_t *mc_normal_extender_board(void)
{
    return &ev15n46a;
}
