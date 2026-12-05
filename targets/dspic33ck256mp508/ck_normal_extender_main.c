#include "ck_normal_extender.h"

static ck_normal_extender_t image;
volatile mcu_hal_status_t ck_normal_extender_boot_status = MCU_HAL_ESTATE;

int main(void)
{
    ck_normal_extender_boot_status =
        ck_normal_extender_initialize(&image, ck_normal_extender_board());
    for (;;) {
        /* Transport init can be pending because SS was already low. Its
         * initialized state is safe and poll retries preparation after SS
         * rises. Descriptor/native initialization failures remain inert. */
        if (image.transport.initialized) {
            ck_normal_extender_poll(&image);
            if (pe_spi_transport_ready(&image.transport))
                ck_normal_extender_boot_status = MCU_HAL_OK;
        }
        /* No sleep: the polled link requires a reviewed worst-case service
         * interval. A default unresolved board remains inert here. */
    }
}
