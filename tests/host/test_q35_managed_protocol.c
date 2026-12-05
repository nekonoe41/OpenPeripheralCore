#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../targets/pic18f56q35/experimental/q35_managed_protocol.h"

static void make_valid(uint8_t frame[Q35_MANAGED_FRAME_BYTES])
{
    memset(frame, 0, Q35_MANAGED_FRAME_BYTES);
    frame[Q35_MANAGED_CMD_MAGIC] = Q35_MANAGED_COMMAND_MAGIC;
    frame[Q35_MANAGED_CMD_SEQUENCE] = UINT8_C(0x01);
    frame[Q35_MANAGED_CMD_FLAGS] = Q35_MANAGED_FLAG_OUTPUT_ENABLE;
    frame[Q35_MANAGED_CMD_GPIO] = UINT8_C(0xA5);
    frame[Q35_MANAGED_CMD_PWM] = UINT8_C(0x80);
    frame[Q35_MANAGED_CMD_VERSION] = Q35_MANAGED_PROTOCOL_VERSION;
    frame[Q35_MANAGED_CMD_CRC] =
        q35_managed_crc8(frame, Q35_MANAGED_CMD_CRC);
}

int main(void)
{
    uint8_t command[Q35_MANAGED_FRAME_BYTES];
    uint8_t response[Q35_MANAGED_FRAME_BYTES];
    q35_managed_response_state_t state;

    assert(Q35_MANAGED_STATUS_COMM_ERROR == UINT8_C(0x08));
    assert(Q35_MANAGED_STATUS_LEASE_EXPIRED == UINT8_C(0x10));
    assert(Q35_MANAGED_STATUS_PWM_BUSY == UINT8_C(0x20));

    make_valid(command);
    assert(command[Q35_MANAGED_CMD_CRC] == UINT8_C(0x5A));
    assert(q35_managed_validate_command(command) == Q35_MANAGED_COMMAND_VALID);

    command[Q35_MANAGED_CMD_MAGIC] = 0u;
    assert(q35_managed_validate_command(command) == Q35_MANAGED_COMMAND_BAD_MAGIC);
    make_valid(command);

    command[Q35_MANAGED_CMD_FLAGS] = UINT8_C(0x80);
    command[Q35_MANAGED_CMD_CRC] =
        q35_managed_crc8(command, Q35_MANAGED_CMD_CRC);
    assert(q35_managed_validate_command(command) == Q35_MANAGED_COMMAND_BAD_FLAGS);
    make_valid(command);

    command[Q35_MANAGED_CMD_VERSION] = UINT8_C(0x01);
    command[Q35_MANAGED_CMD_CRC] =
        q35_managed_crc8(command, Q35_MANAGED_CMD_CRC);
    assert(q35_managed_validate_command(command) == Q35_MANAGED_COMMAND_BAD_VERSION);
    make_valid(command);

    command[Q35_MANAGED_CMD_RESERVED] = 1u;
    command[Q35_MANAGED_CMD_CRC] =
        q35_managed_crc8(command, Q35_MANAGED_CMD_CRC);
    assert(q35_managed_validate_command(command) == Q35_MANAGED_COMMAND_BAD_RESERVED);
    make_valid(command);

    command[Q35_MANAGED_CMD_CRC] ^= UINT8_C(0x01);
    assert(q35_managed_validate_command(command) == Q35_MANAGED_COMMAND_BAD_CRC);

    memset(&state, 0, sizeof(state));
    state.ack_sequence = UINT8_C(0x01);
    state.status = (uint8_t)(
        Q35_MANAGED_STATUS_OUTPUT_ENABLED |
        Q35_MANAGED_STATUS_LEASE_ACTIVE |
        Q35_MANAGED_STATUS_ADC_VALID);
    state.applied_gpio = UINT8_C(0xA5);
    state.applied_pwm = UINT8_C(0x80);
    state.portd_sample = UINT8_C(0xA5);
    state.adc_result = UINT16_C(0x0234);

    q35_managed_build_response(&state, response);
    assert(response[0] == UINT8_C(0x5A));
    assert(response[1] == UINT8_C(0x01));
    assert((response[2] & UINT8_C(0x3F)) == UINT8_C(0x07));
    assert((response[2] >> 6) == UINT8_C(0x02));
    assert(response[3] == UINT8_C(0xA5));
    assert(response[4] == UINT8_C(0x80));
    assert(response[5] == UINT8_C(0xA5));
    assert(response[6] == UINT8_C(0x34));
    assert(response[7] == UINT8_C(0x3D));
    assert(q35_managed_crc8(response, 7u) == response[7]);

    state.status = (uint8_t)(
        Q35_MANAGED_STATUS_COMM_ERROR |
        Q35_MANAGED_STATUS_LEASE_EXPIRED |
        Q35_MANAGED_STATUS_PWM_BUSY);
    state.adc_result = UINT16_C(0x0000);
    q35_managed_build_response(&state, response);
    assert((response[2] & UINT8_C(0x3F)) == UINT8_C(0x38));
    assert(q35_managed_crc8(response, 7u) == response[7]);

    puts("Q35 managed protocol host tests: PASS");
    return 0;
}
