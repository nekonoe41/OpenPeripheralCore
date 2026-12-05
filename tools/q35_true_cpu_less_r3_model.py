#!/usr/bin/env python3
"""Behavioral authority model for Q35 true runtime-CPU-less R3.

This module is a verification oracle. It is not PIC firmware and it does not
weaken the requirement for an official exact-device CLB image.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
from enum import Enum, auto
from typing import Iterable

COMMAND_MAGIC = 0xA5
RESPONSE_MAGIC = 0x5A
PROTOCOL_VERSION = 0x02
FRAME_BYTES = 8
FRAME_BITS = 64

FLAG_OUTPUT_ENABLE = 0x01
FLAG_CLEAR_STICKY = 0x02
FLAG_ALLOWED = FLAG_OUTPUT_ENABLE | FLAG_CLEAR_STICKY

STATUS_OUTPUT_ENABLED = 0x01
STATUS_LEASE_ACTIVE = 0x02
STATUS_ADC_VALID = 0x04
STATUS_COMM_ERROR = 0x08
STATUS_LEASE_EXPIRED = 0x10
STATUS_PWM_BUSY = 0x20
STATUS_LOW_MASK = 0x3F


class Disposition(Enum):
    ACCEPTED = auto()
    REJECTED_MALFORMED = auto()
    REJECTED_PWM_BUSY = auto()


@dataclass(frozen=True)
class TransactionResult:
    disposition: Disposition
    response_before_command: bytes


@dataclass
class HardwareState:
    ack_sequence: int = 0xFF
    accepted_gpio: int = 0
    accepted_pwm: int = 0
    output_enabled: bool = False
    lease_active: bool = False
    comm_error_sticky: bool = False
    lease_expired_sticky: bool = False
    pwm_busy: bool = False
    adc_valid: bool = False
    adc_result: int = 0

    def status(self) -> int:
        status = 0
        if self.output_enabled:
            status |= STATUS_OUTPUT_ENABLED
        if self.lease_active:
            status |= STATUS_LEASE_ACTIVE
        if self.adc_valid:
            status |= STATUS_ADC_VALID
        if self.comm_error_sticky:
            status |= STATUS_COMM_ERROR
        if self.lease_expired_sticky:
            status |= STATUS_LEASE_EXPIRED
        if self.pwm_busy:
            status |= STATUS_PWM_BUSY
        return status

    def logical_output_image(self) -> int:
        return self.accepted_gpio if self.output_enabled and self.lease_active else 0

    def response(self) -> bytes:
        adc = self.adc_result & 0x03FF
        frame = bytearray(
            [
                RESPONSE_MAGIC,
                self.ack_sequence,
                ((adc >> 8) << 6) | (self.status() & STATUS_LOW_MASK),
                self.accepted_gpio,
                self.accepted_pwm,
                self.logical_output_image(),
                adc & 0xFF,
                0,
            ]
        )
        frame[7] = crc8(frame[:7])
        return bytes(frame)

    def adc_complete(self, value: int) -> None:
        if not 0 <= value <= 0x03FF:
            raise ValueError("ADC result must be 0..1023")
        self.adc_result = value
        self.adc_valid = True

    def pwm_apply_complete(self) -> None:
        self.pwm_busy = False

    def timeout(self) -> None:
        if self.output_enabled or self.lease_active:
            self.output_enabled = False
            self.lease_active = False
            self.accepted_gpio = 0
            self.accepted_pwm = 0
            self.pwm_busy = False
            self.lease_expired_sticky = True

    def transact(
        self,
        wire: bytes,
        *,
        observed_bits: int = FRAME_BITS,
        timeout_coincident: bool = False,
        pwm_apply_complete_coincident: bool = False,
    ) -> TransactionResult:
        """Apply one SS transaction with deterministic event priority.

        The response returned was prepared from state before the command.
        Hardware event priority is:
          1. snapshot/response already shifted,
          2. timeout-safe processing,
          3. PWM apply-complete processing,
          4. frame validation and accepted commit.
        Thus a valid enabled frame coincident with timeout re-enables outputs
        and reloads the lease from a clean disabled state.
        """
        response_before = self.response()

        if timeout_coincident:
            self.timeout()
        if pwm_apply_complete_coincident:
            self.pwm_apply_complete()

        validation_error = validate_command(wire, observed_bits=observed_bits)
        if validation_error is not None:
            self.comm_error_sticky = True
            return TransactionResult(Disposition.REJECTED_MALFORMED, response_before)

        flags = wire[2]
        requested_enable = bool(flags & FLAG_OUTPUT_ENABLE)
        requested_gpio = wire[3]
        requested_pwm = wire[4]

        if (
            requested_enable
            and self.output_enabled
            and self.pwm_busy
            and requested_pwm != self.accepted_pwm
        ):
            return TransactionResult(Disposition.REJECTED_PWM_BUSY, response_before)

        if flags & FLAG_CLEAR_STICKY:
            self.comm_error_sticky = False
            self.lease_expired_sticky = False

        self.ack_sequence = wire[1]

        if not requested_enable:
            self.output_enabled = False
            self.lease_active = False
            self.accepted_gpio = 0
            self.accepted_pwm = 0
            self.pwm_busy = False
            return TransactionResult(Disposition.ACCEPTED, response_before)

        was_enabled = self.output_enabled
        old_pwm = self.accepted_pwm
        self.output_enabled = True
        self.lease_active = True
        self.accepted_gpio = requested_gpio
        self.accepted_pwm = requested_pwm

        if was_enabled and requested_pwm != old_pwm:
            self.pwm_busy = True
        else:
            # Initial application is required to be an immediate safe hardware
            # initialization; subsequent changed values wait for apply-complete.
            self.pwm_busy = False

        return TransactionResult(Disposition.ACCEPTED, response_before)


def crc8(data: Iterable[int]) -> int:
    crc = 0
    for raw in data:
        value = int(raw)
        if not 0 <= value <= 0xFF:
            raise ValueError("CRC input must contain bytes")
        crc ^= value
        for _ in range(8):
            crc = (((crc << 1) ^ 0x07) & 0xFF) if crc & 0x80 else ((crc << 1) & 0xFF)
    return crc


def encode_command(
    sequence: int,
    gpio: int,
    pwm: int,
    *,
    output_enable: bool,
    clear_sticky: bool = False,
) -> bytes:
    for value, name in ((sequence, "sequence"), (gpio, "gpio"), (pwm, "pwm")):
        if not 0 <= value <= 0xFF:
            raise ValueError(f"{name} must be 0..255")
    flags = (FLAG_OUTPUT_ENABLE if output_enable else 0) | (
        FLAG_CLEAR_STICKY if clear_sticky else 0
    )
    frame = bytearray(
        [COMMAND_MAGIC, sequence, flags, gpio, pwm, PROTOCOL_VERSION, 0, 0]
    )
    frame[7] = crc8(frame[:7])
    return bytes(frame)


def validate_command(wire: bytes, *, observed_bits: int = FRAME_BITS) -> str | None:
    if observed_bits != FRAME_BITS or len(wire) != FRAME_BYTES:
        return "bad_length"
    if wire[0] != COMMAND_MAGIC:
        return "bad_magic"
    if wire[2] & ~FLAG_ALLOWED:
        return "bad_flags"
    if wire[5] != PROTOCOL_VERSION:
        return "bad_version"
    if wire[6] != 0:
        return "bad_reserved"
    if crc8(wire[:7]) != wire[7]:
        return "bad_crc"
    return None


def parse_hex(text: str) -> bytes:
    try:
        return bytes(int(token, 16) for token in text.replace(",", " ").split())
    except ValueError as exc:
        raise argparse.ArgumentTypeError("expected hexadecimal bytes") from exc


def decode_response(frame: bytes) -> dict[str, int]:
    if len(frame) != FRAME_BYTES:
        raise ValueError("response must contain exactly eight bytes")
    if frame[0] != RESPONSE_MAGIC:
        raise ValueError("bad response magic")
    if crc8(frame[:7]) != frame[7]:
        raise ValueError("bad response CRC")
    return {
        "ack_sequence": frame[1],
        "status": frame[2] & STATUS_LOW_MASK,
        "accepted_gpio": frame[3],
        "accepted_pwm": frame[4],
        "logical_output_image": frame[5],
        "adc_result": ((frame[2] >> 6) << 8) | frame[6],
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)

    encode = sub.add_parser("encode")
    encode.add_argument("--seq", type=lambda s: int(s, 0), required=True)
    encode.add_argument("--gpio", type=lambda s: int(s, 0), required=True)
    encode.add_argument("--pwm", type=lambda s: int(s, 0), required=True)
    encode.add_argument("--enable", action="store_true")
    encode.add_argument("--clear-sticky", action="store_true")

    decode = sub.add_parser("decode-response")
    decode.add_argument("frame", type=parse_hex)

    args = parser.parse_args()
    if args.command == "encode":
        result = encode_command(
            args.seq,
            args.gpio,
            args.pwm,
            output_enable=args.enable,
            clear_sticky=args.clear_sticky,
        )
        print(" ".join(f"{value:02X}" for value in result))
        return

    decoded = decode_response(args.frame)
    print(" ".join(f"{key}={value}" for key, value in decoded.items()))


if __name__ == "__main__":
    main()
