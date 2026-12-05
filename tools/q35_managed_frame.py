#!/usr/bin/env python3
"""Encode Q35 managed Port Extender commands and decode delayed replies."""
from __future__ import annotations

import argparse

CMD_MAGIC = 0xA5
RSP_MAGIC = 0x5A
PROTOCOL_VERSION = 0x02
FRAME_BYTES = 8
FLAG_OUTPUT_ENABLE = 0x01
FLAG_CLEAR_STICKY = 0x02

STATUS = {
    0x01: "OUTPUT_ENABLED",
    0x02: "LEASE_ACTIVE",
    0x04: "ADC_VALID",
    0x08: "COMM_ERROR_STICKY",
    0x10: "LEASE_EXPIRED_STICKY",
    0x20: "PWM_BUSY",
}


def crc8(data: bytes) -> int:
    crc = 0
    for value in data:
        crc ^= value
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc


def parse_u8(text: str) -> int:
    value = int(text, 0)
    if not 0 <= value <= 0xFF:
        raise argparse.ArgumentTypeError("expected 0..255")
    return value


def encode(seq: int, gpio: int, pwm: int, enable: bool, clear: bool) -> bytes:
    flags = (FLAG_OUTPUT_ENABLE if enable else 0) | (FLAG_CLEAR_STICKY if clear else 0)
    frame = bytearray([CMD_MAGIC, seq, flags, gpio, pwm, PROTOCOL_VERSION, 0, 0])
    frame[7] = crc8(frame[:7])
    return bytes(frame)


def decode(text: str) -> str:
    raw = bytes(int(token, 16) for token in text.replace(",", " ").split())
    if len(raw) != FRAME_BYTES:
        raise SystemExit("response must contain exactly 8 hex bytes")
    if raw[0] != RSP_MAGIC:
        raise SystemExit(f"bad response magic 0x{raw[0]:02X}")
    if crc8(raw[:7]) != raw[7]:
        raise SystemExit("response CRC mismatch")
    status_byte = raw[2]
    status_low = status_byte & 0x3F
    adc = ((status_byte >> 6) << 8) | raw[6]
    names = [name for mask, name in STATUS.items() if status_low & mask]
    return (
        f"ack_seq=0x{raw[1]:02X} status={','.join(names) or 'none'} "
        f"applied_gpio=0x{raw[3]:02X} applied_pwm=0x{raw[4]:02X} "
        f"portd=0x{raw[5]:02X} adc={adc}"
    )


def main() -> None:
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)

    enc = sub.add_parser("encode")
    enc.add_argument("--seq", type=parse_u8, required=True)
    enc.add_argument("--gpio", type=parse_u8, required=True)
    enc.add_argument("--pwm", type=parse_u8, required=True)
    enc.add_argument("--enable", action="store_true")
    enc.add_argument("--clear-sticky", action="store_true")

    dec = sub.add_parser("decode")
    dec.add_argument("frame", help='8 response bytes, e.g. "5A 01 07 A5 80 A5 00 xx"')

    args = parser.parse_args()
    if args.command == "encode":
        frame = encode(args.seq, args.gpio, args.pwm, args.enable, args.clear_sticky)
        print(" ".join(f"{value:02X}" for value in frame))
    else:
        print(decode(args.frame))


if __name__ == "__main__":
    main()
