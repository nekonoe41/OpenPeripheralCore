#ifndef Q35_HW_ENDPOINT_H
#define Q35_HW_ENDPOINT_H

#include <stdint.h>

/*
 * PIC18F56Q35 / EV55P36A experimental hardware-only mailbox.
 *
 * This API is deliberately target-private. It is not part of the portable
 * mcu_hal_* contract: DMA, PPS, PWM reload, and ADC auto-trigger topology are
 * device-specific implementation details.
 */

#define Q35_HW_ENDPOINT_IMPLEMENTATION_VERSION_MAJOR UINT8_C(2)
#define Q35_HW_ENDPOINT_IMPLEMENTATION_VERSION_MINOR UINT8_C(3)
#define Q35_HW_ENDPOINT_IMPLEMENTATION_VERSION_PATCH UINT8_C(0)
#define Q35_HW_ENDPOINT_WIRE_PROTOCOL_VERSION         UINT8_C(1)
#define Q35_HW_ENDPOINT_FRAME_BYTES                   UINT8_C(4)

enum {
    Q35_HW_ENDPOINT_FRAME_GPIO = 0u,
    Q35_HW_ENDPOINT_FRAME_PWM_DUTY = 1u,
    Q35_HW_ENDPOINT_FRAME_RESERVED = 2u,
    Q35_HW_ENDPOINT_FRAME_SEQUENCE = 3u
};

/*
 * Initializes the EV55P36A binding and arms implementation v2.3.
 *
 * Wire protocol v1 (exactly four bytes per active-low SS transaction):
 *   byte 0 -> RD7:RD0 output bitmap
 *   byte 1 -> PWM1 S1P1 duty code (0..255)
 *   byte 2 -> reserved, host shall transmit 0
 *   byte 3 -> sequence/opaque byte retained in the RX mailbox
 *
 * ADC0 is fixed to RF0/ANF0. A rising edge on RA7/SPI1 SS (end of frame)
 * starts a conversion through ADACTPPS with no CPU service.
 *
 * Returns 0 if PPS or arbiter state is already locked/conflicting, or if a
 * required lock cannot be established. Physical operation remains a HIL gate.
 * Every failure path leaves GPIO low, PWM/SPI/ADC disabled, and RF4 high-Z.
 */
uint8_t q35_hw_endpoint_initialize(void);

/*
 * Disable SPI/DMA/PWM/ADC and establish the target-private safe terminal state.
 * This function is idempotent and may be called after a failed initialization.
 */
void q35_hw_endpoint_safe_stop(void);

/* Last DMA receive mailbox. Read only while CPU is deliberately awake. */
const volatile uint8_t *q35_hw_endpoint_rx_mailbox(void);

/*
 * Enter PIC18 Idle forever. Peripherals continue running. No interrupt is
 * required for steady-state SPI -> DMA -> GPIO/PWM and SS -> ADC operation.
 */
void q35_hw_endpoint_idle_forever(void);

#endif
