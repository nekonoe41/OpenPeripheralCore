#ifndef AK_NORMAL_EXTENDER_H
#define AK_NORMAL_EXTENDER_H

#include "pe_spi_transport.h"

/* Standalone dsPIC33AK128MC105 implementation; the exact MC106 adapter may
 * reuse this reviewed register implementation. Never link the master HAL.
 * RP numbers are silicon pin identifiers, not a proposed board wiring map.
 * reviewed records schematic/pin/electrical/ownership review, not measured HIL.
 * Polling timing must still be measured on the named physical board.
 */
typedef struct {
    bool reviewed;
    uint8_t ss_rp, sck_rp, sdi_rp, sdo_rp, ready_rp;
    uint8_t gpio_rp, pwm_rp;
    uint8_t spi_mode;
    pe_profile_t profile;
} ak_normal_extender_board_t;

#define AK_NORMAL_EXTENDER_GPIO_TOKEN ((mcu_hal_gpio_t)0xA001u)
#define AK_NORMAL_EXTENDER_TICK_US 2u
#if defined(AK_NORMAL_EXTENDER_MC106)
#define AK_NORMAL_EXTENDER_ADC_RP 8u /* ADC1 AN6, RA7, 64-pin package pin 2 */
#define AK_NORMAL_EXTENDER_ADC_PINSEL 6u
#else
#define AK_NORMAL_EXTENDER_ADC_RP 3u /* ADC1 AN0, RA2, 48-pin package pin 8 */
#define AK_NORMAL_EXTENDER_ADC_PINSEL 0u
#endif

extern const ak_normal_extender_board_t ak_normal_extender_board;
/* Board-owned fresh nonzero boot/reinitialization token, never a fixed token. */
uint32_t ak_normal_extender_boot_session(void);

mcu_hal_status_t ak_normal_extender_initialize(
    const ak_normal_extender_board_t *board, uint32_t fresh_session,
    pe_t *service, pe_spi_transport_t *transport);
/* Evaluation only: outputs remain safe pending the host SESSION handshake.
 * This does not supply persistent replay protection across target resets. */
mcu_hal_status_t ak_normal_extender_initialize_host_session(
    const ak_normal_extender_board_t *board,
    pe_t *service, pe_spi_transport_t *transport);
void ak_normal_extender_poll(pe_spi_transport_t *transport);
void ak_normal_extender_shutdown(void);

#endif
