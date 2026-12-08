#ifndef AK_MPS506_TOUCH_EXTENDER_H
#define AK_MPS506_TOUCH_EXTENDER_H

#include <xc.h>
#if !defined(__dsPIC33AK512MPS506__)
#error "This normal PortExtender touch image requires dsPIC33AK512MPS506"
#endif
#include "pe_spi_transport.h"
#include "ak_touch_provider.h"

typedef struct {
    bool reviewed;
    uint8_t ss_rp, sck_rp, sdi_rp, sdo_rp, ready_rp, gpio_rp, pwm_rp;
    uint8_t spi_mode;
    pe_profile_t profile;
} ak_touch_extender_board_t;

#define AK_TOUCH_EXTENDER_GPIO_TOKEN ((mcu_hal_gpio_t)0xA501u)
#define AK_TOUCH_EXTENDER_TICK_US 2u
extern const ak_touch_extender_board_t ak_touch_extender_board;
mcu_hal_status_t ak_touch_extender_initialize(
    const ak_touch_extender_board_t *, uint32_t, pe_t *, pe_spi_transport_t *);
mcu_hal_status_t ak_touch_extender_initialize_host_session(
    const ak_touch_extender_board_t *, pe_t *, pe_spi_transport_t *);
void ak_touch_extender_poll(pe_spi_transport_t *);
void ak_touch_extender_shutdown(void);
#endif
