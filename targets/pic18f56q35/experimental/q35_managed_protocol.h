#ifndef Q35_MANAGED_PROTOCOL_H
#define Q35_MANAGED_PROTOCOL_H

#include <stdint.h>

#define Q35_MANAGED_PROTOCOL_VERSION UINT8_C(2)
#define Q35_MANAGED_FRAME_BYTES UINT8_C(8)

#define Q35_MANAGED_COMMAND_MAGIC UINT8_C(0xA5)
#define Q35_MANAGED_RESPONSE_MAGIC UINT8_C(0x5A)

#define Q35_MANAGED_FLAG_OUTPUT_ENABLE UINT8_C(0x01)
#define Q35_MANAGED_FLAG_CLEAR_STICKY UINT8_C(0x02)
#define Q35_MANAGED_FLAG_ALLOWED_MASK UINT8_C(0x03)

/* Response byte2 low six bits; byte2[7:6] carries ADC[9:8]. */
#define Q35_MANAGED_STATUS_OUTPUT_ENABLED UINT8_C(0x01)
#define Q35_MANAGED_STATUS_LEASE_ACTIVE UINT8_C(0x02)
#define Q35_MANAGED_STATUS_ADC_VALID UINT8_C(0x04)
#define Q35_MANAGED_STATUS_COMM_ERROR UINT8_C(0x08)
#define Q35_MANAGED_STATUS_LEASE_EXPIRED UINT8_C(0x10)
#define Q35_MANAGED_STATUS_PWM_BUSY UINT8_C(0x20)
#define Q35_MANAGED_STATUS_LOW_MASK UINT8_C(0x3F)

enum {
    Q35_MANAGED_CMD_MAGIC = 0u,
    Q35_MANAGED_CMD_SEQUENCE = 1u,
    Q35_MANAGED_CMD_FLAGS = 2u,
    Q35_MANAGED_CMD_GPIO = 3u,
    Q35_MANAGED_CMD_PWM = 4u,
    Q35_MANAGED_CMD_VERSION = 5u,
    Q35_MANAGED_CMD_RESERVED = 6u,
    Q35_MANAGED_CMD_CRC = 7u
};

enum {
    Q35_MANAGED_RSP_MAGIC = 0u,
    Q35_MANAGED_RSP_ACK_SEQUENCE = 1u,
    Q35_MANAGED_RSP_STATUS_ADC_HI = 2u,
    Q35_MANAGED_RSP_APPLIED_GPIO = 3u,
    Q35_MANAGED_RSP_APPLIED_PWM = 4u,
    Q35_MANAGED_RSP_PORTD_SAMPLE = 5u,
    Q35_MANAGED_RSP_ADC_LO = 6u,
    Q35_MANAGED_RSP_CRC = 7u
};

typedef enum {
    Q35_MANAGED_COMMAND_VALID = 0,
    Q35_MANAGED_COMMAND_BAD_MAGIC,
    Q35_MANAGED_COMMAND_BAD_FLAGS,
    Q35_MANAGED_COMMAND_BAD_VERSION,
    Q35_MANAGED_COMMAND_BAD_RESERVED,
    Q35_MANAGED_COMMAND_BAD_CRC
} q35_managed_command_result_t;

typedef struct {
    uint8_t ack_sequence;
    uint8_t status;
    uint8_t applied_gpio;
    uint8_t applied_pwm;
    uint8_t portd_sample;
    uint16_t adc_result;
} q35_managed_response_state_t;

/* CRC-8/ATM: poly=0x07, init=0x00, refin=false, refout=false, xorout=0x00. */
uint8_t q35_managed_crc8(const uint8_t *data, uint8_t length);

q35_managed_command_result_t
q35_managed_validate_command(const uint8_t frame[Q35_MANAGED_FRAME_BYTES]);

void q35_managed_build_response(
    const q35_managed_response_state_t *state,
    uint8_t frame[Q35_MANAGED_FRAME_BYTES]);

#endif
