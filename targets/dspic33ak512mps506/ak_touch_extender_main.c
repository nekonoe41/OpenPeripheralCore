#include "ak_touch_extender.h"
static pe_t service;
static pe_spi_transport_t transport;
volatile mcu_hal_status_t ak_touch_extender_boot_status;
int main(void)
{
    ak_touch_extender_boot_status = ak_touch_extender_initialize_host_session(
        &ak_touch_extender_board, &service, &transport);
    if (ak_touch_extender_boot_status != MCU_HAL_OK)
        for (;;) { /* Inspect boot_status with PKOB4; outputs stay safe. */ }
    for (;;) ak_touch_extender_poll(&transport);
}
