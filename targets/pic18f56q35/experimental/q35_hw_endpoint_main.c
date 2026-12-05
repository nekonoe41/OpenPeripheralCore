#include <xc.h>
#include <stdint.h>
#include "q35_hw_endpoint.h"

/*
 * Debugger-visible terminal status. This value is retained in RAM and is never
 * driven onto application-facing GPIO pins.
 */
volatile uint8_t q35_hw_endpoint_terminal_status;

#define Q35_HW_ENDPOINT_STATUS_RESET        UINT8_C(0x00)
#define Q35_HW_ENDPOINT_STATUS_ARMED        UINT8_C(0xA0)
#define Q35_HW_ENDPOINT_STATUS_INIT_FAILURE UINT8_C(0xE0)

int main(void)
{
    q35_hw_endpoint_terminal_status = Q35_HW_ENDPOINT_STATUS_RESET;

    if (q35_hw_endpoint_initialize() == 0u) {
        q35_hw_endpoint_safe_stop();
        q35_hw_endpoint_terminal_status =
            Q35_HW_ENDPOINT_STATUS_INIT_FAILURE;
        for (;;) {
        }
    }

    q35_hw_endpoint_terminal_status = Q35_HW_ENDPOINT_STATUS_ARMED;
    q35_hw_endpoint_idle_forever();
    return 0;
}
