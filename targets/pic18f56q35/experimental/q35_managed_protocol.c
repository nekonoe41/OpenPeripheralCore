#include "q35_managed_protocol.h"

uint8_t q35_managed_crc8(const uint8_t *data, uint8_t length)
{
    uint8_t crc = UINT8_C(0x00);
    uint8_t i;
    uint8_t bit;

    for (i = 0u; i < length; ++i) {
        crc ^= data[i];
        for (bit = 0u; bit < 8u; ++bit) {
            crc = (crc & UINT8_C(0x80)) != 0u
                ? (uint8_t)((uint8_t)(crc << 1) ^ UINT8_C(0x07))
                : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

q35_managed_command_result_t
q35_managed_validate_command(const uint8_t frame[Q35_MANAGED_FRAME_BYTES])
{
    if (frame[Q35_MANAGED_CMD_MAGIC] != Q35_MANAGED_COMMAND_MAGIC) {
        return Q35_MANAGED_COMMAND_BAD_MAGIC;
    }

    if ((frame[Q35_MANAGED_CMD_FLAGS] &
         (uint8_t)~Q35_MANAGED_FLAG_ALLOWED_MASK) != 0u) {
        return Q35_MANAGED_COMMAND_BAD_FLAGS;
    }

    if (frame[Q35_MANAGED_CMD_VERSION] != Q35_MANAGED_PROTOCOL_VERSION) {
        return Q35_MANAGED_COMMAND_BAD_VERSION;
    }

    if (frame[Q35_MANAGED_CMD_RESERVED] != 0u) {
        return Q35_MANAGED_COMMAND_BAD_RESERVED;
    }

    if (q35_managed_crc8(frame, Q35_MANAGED_CMD_CRC) !=
        frame[Q35_MANAGED_CMD_CRC]) {
        return Q35_MANAGED_COMMAND_BAD_CRC;
    }

    return Q35_MANAGED_COMMAND_VALID;
}

void q35_managed_build_response(
    const q35_managed_response_state_t *state,
    uint8_t frame[Q35_MANAGED_FRAME_BYTES])
{
    uint16_t adc = (uint16_t)(state->adc_result & UINT16_C(0x03FF));

    frame[Q35_MANAGED_RSP_MAGIC] = Q35_MANAGED_RESPONSE_MAGIC;
    frame[Q35_MANAGED_RSP_ACK_SEQUENCE] = state->ack_sequence;
    frame[Q35_MANAGED_RSP_STATUS_ADC_HI] =
        (uint8_t)((state->status & Q35_MANAGED_STATUS_LOW_MASK) |
                  (uint8_t)(((adc >> 8) & UINT16_C(0x0003)) << 6));
    frame[Q35_MANAGED_RSP_APPLIED_GPIO] = state->applied_gpio;
    frame[Q35_MANAGED_RSP_APPLIED_PWM] = state->applied_pwm;
    frame[Q35_MANAGED_RSP_PORTD_SAMPLE] = state->portd_sample;
    frame[Q35_MANAGED_RSP_ADC_LO] = (uint8_t)(adc & UINT16_C(0x00FF));
    frame[Q35_MANAGED_RSP_CRC] =
        q35_managed_crc8(frame, Q35_MANAGED_RSP_CRC);
}
