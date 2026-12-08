#include "ck_normal_extender.h"

static ck_normal_extender_t image;
volatile mcu_hal_status_t ck_mtch2120_boot_status = MCU_HAL_ESTATE;

int main(void)
{
    ck_mtch2120_boot_status =
        ck_normal_extender_initialize(&image, ck_normal_extender_board());
    for (;;) {
        if (image.transport.initialized) {
            ck_normal_extender_poll(&image);
            if (pe_spi_transport_ready(&image.transport))
                ck_mtch2120_boot_status = MCU_HAL_OK;
        }
    }
}
