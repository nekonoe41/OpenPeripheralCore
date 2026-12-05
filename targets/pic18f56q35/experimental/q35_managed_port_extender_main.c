#include <stdint.h>

#include "q35_managed_port_extender.h"

volatile uint8_t q35_managed_terminal_status;

int main(void)
{
    q35_managed_terminal_status = UINT8_C(0x00);

    if (q35_managed_port_extender_initialize() == 0u) {
        q35_managed_port_extender_safe_stop();
        q35_managed_terminal_status = UINT8_C(0xE0);
        for (;;) {
        }
    }

    q35_managed_terminal_status = UINT8_C(0xA0);
    q35_managed_port_extender_idle_forever();
    return 0;
}
