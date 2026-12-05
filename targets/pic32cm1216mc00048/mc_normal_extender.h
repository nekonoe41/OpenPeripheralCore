#ifndef MC_NORMAL_EXTENDER_H
#define MC_NORMAL_EXTENDER_H

#include "../../experimental/normal-port-extender/pe_spi_transport.h"
#include "mc_normal_extender_pins.h"

/* Image-internal board policy. The unresolved build accepts SERCOM0 PADs on
 * PA04..PA07 mux D or PA08..PA11 mux C. MC_NORMAL_EXTENDER_EV15N46A explicitly
 * selects SERCOM1 PA16..PA19 mux C and PA20 native GPIO composition.
 * A board must review electrical loads, host pacing, SS timing and session
 * persistence before setting reviewed=true. Mode 0, MSB-first, 8-bit only.
 */
typedef struct {
    bool reviewed;
    bool host_session; /* explicit evaluation-only session-zero boot */
    uint8_t pad_pin[4];
    uint8_t dopo, dipo;
    uint8_t ready_pin; /* PA18/20/21, excluding used resources; active-high */
    uint32_t capabilities;
    mcu_hal_tick_t lease_ticks, operation_timeout_ticks;
    bool gpio_safe_level;
    mcu_hal_gpio_drive_t gpio_drive;
    uint32_t pwm_frequency_hz;
    mcu_hal_pwm_polarity_t pwm_polarity;
    mcu_hal_pwm_stop_state_t pwm_stop_state;
    uint32_t adc_vddana_uv; /* measured/configured VDDANA: native INTVCC2 */
    mcu_hal_status_t (*fresh_session)(uint32_t *session);
} mc_normal_extender_board_t;

/* Default is unresolved. MC_NORMAL_EXTENDER_EV15N46A selects the concrete
 * evaluation provider; MC_NORMAL_EXTENDER_EXTERNAL_BOARD selects a reviewed
 * integrator-supplied provider. Define only one of these for the whole image. */
extern const mc_normal_extender_board_t mc_normal_extender_unresolved_board;
const mc_normal_extender_board_t *mc_normal_extender_board(void);

mcu_hal_status_t mc_normal_extender_profile(
    const mc_normal_extender_board_t *board, pe_profile_t *profile);
mcu_hal_status_t mc_normal_extender_initialize(
    const mc_normal_extender_board_t *board, pe_spi_hw_t *hardware);
bool mc_normal_extender_platform_ready(void);

/* Single image owns SysTick and the bound 1-ms native clock. ISR only counts
 * time; all SERCOM, protocol and native HAL work remains task-context polling.
 */
void SysTick_Handler(void);
extern volatile mcu_hal_status_t mc_normal_extender_boot_status;

#endif
