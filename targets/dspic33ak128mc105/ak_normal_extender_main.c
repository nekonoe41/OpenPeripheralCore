#include "ak_normal_extender.h"
static pe_t service;
static pe_spi_transport_t transport;
volatile mcu_hal_status_t ak_normal_extender_boot_status;
int main(void)
{
    ak_normal_extender_boot_status = ak_normal_extender_initialize(&ak_normal_extender_board,
            ak_normal_extender_boot_session(), &service, &transport);
    if (ak_normal_extender_boot_status != MCU_HAL_OK)
        for (;;) { /* Inert fail-closed image; debugger can read boot status. */ }
    for (;;) ak_normal_extender_poll(&transport);
}
