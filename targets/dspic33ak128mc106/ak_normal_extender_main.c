#include "ak_normal_extender.h"
static pe_t service;
static pe_spi_transport_t transport;
volatile mcu_hal_status_t ak_normal_extender_boot_status;
int main(void)
{
    ak_normal_extender_boot_status = ak_normal_extender_initialize_host_session(
        &ak_normal_extender_board, &service, &transport);
    if (ak_normal_extender_boot_status != MCU_HAL_OK)
        for (;;) { /* Observe boot_status with PKOB4 if hardware init fails. */ }
    for (;;) ak_normal_extender_poll(&transport);
}
