#!/usr/bin/env python3
"""Offline host wire codec for the experimental normal Port Extender v1.

This does not open SPI or send anything. Consume the previous-transaction reply
and correlate its session/sequence/phase before deciding whether to retry.
"""
from __future__ import annotations

import argparse
import json
import struct
import zlib

FRAME_SIZE = 48
OPCODES = {"hello": 0, "status": 1, "arm": 2, "disarm": 3, "keepalive": 4,
           "gpio-write": 5, "gpio-read": 6, "pwm-duty": 7, "pwm-start": 8,
           "pwm-stop": 9, "adc-read": 10, "session": 11, "touch-caps": 12,
           "touch-sample": 13, "touch-masks": 14, "touch-scroller": 15, "touch-raw": 16}
STATUSES = ("ok", "bad-frame", "bad-session", "busy", "bad-sequence",
            "not-armed", "unsupported", "range", "hal-error", "expired",
            "faulted", "not-initialized", "touch-stale")
PHASES = ("idle", "accepted", "applied", "failed")


def request(opcode: str, session: int = 0, sequence: int = 0, arg: int = 0) -> bytes:
    for name, value in (("session", session), ("sequence", sequence), ("arg", arg)):
        if not 0 <= value <= 0xffffffff:
            raise ValueError(f"{name} must fit uint32")
    if opcode not in OPCODES:
        raise ValueError("unknown opcode")
    if opcode == "hello" and (session or sequence or arg):
        raise ValueError("HELLO uses zero session, sequence and argument")
    if opcode != "hello" and not session:
        raise ValueError("a nonzero device session from HELLO is required")
    if opcode in ("status", "session") and (sequence or arg):
        raise ValueError("STATUS/SESSION use zero sequence and argument")
    if opcode not in ("hello", "status", "session") and not sequence:
        raise ValueError("commands use nonzero monotonic sequence numbers")
    if opcode == "gpio-write" and arg > 1:
        raise ValueError("GPIO value must be 0 or 1")
    if opcode == "pwm-duty" and arg > 1000000:
        raise ValueError("PWM duty must be 0..1000000 ppm")
    if opcode == "touch-caps" and arg > 4:
        raise ValueError("touch capabilities page must be 0..4")
    if opcode == "touch-scroller" and arg > 3:
        raise ValueError("touch scroller index must be 0..3")
    if opcode == "touch-raw" and arg > 31:
        raise ValueError("touch sensor index must be 0..31")
    if opcode not in ("gpio-write", "pwm-duty", "touch-caps", "touch-scroller", "touch-raw") and arg:
        raise ValueError("this command has no argument")
    frame = bytearray(FRAME_SIZE)
    frame[:4] = b"PE\x01" + bytes([OPCODES[opcode]])
    struct.pack_into("<III", frame, 8, session, sequence, arg)
    struct.pack_into("<I", frame, 44, zlib.crc32(frame[:44]))
    return bytes(frame)


def reply(frame: bytes) -> dict[str, object]:
    if len(frame) != FRAME_SIZE or frame[:3] != b"PR\x01":
        raise ValueError("invalid reply size, magic or version")
    if struct.unpack_from("<I", frame, 44)[0] != zlib.crc32(frame[:44]):
        raise ValueError("reply CRC mismatch")
    opcode, status, phase, flags, health = frame[3:8]
    if status >= len(STATUSES) or phase >= len(PHASES) \
            or health >= len(STATUSES) or flags & ~15:
        raise ValueError("unsupported reply field")
    session, sequence, accepted, applied = struct.unpack_from("<IIII", frame, 8)
    data = struct.unpack_from("<IIII", frame, 24)
    result: dict[str, object] = {
        "opcode": next((name for name, value in OPCODES.items() if value == opcode), f"unknown-{opcode}"),
        "status": STATUSES[status], "phase": PHASES[phase], "health": STATUSES[health],
        "armed": bool(flags & 1), "faulted": bool(flags & 2),
        "safe_confirmed_by_hal": bool(flags & 4), "session": session,
        "needs_session": bool(flags & 8),
        "sequence": sequence, "accepted_sequence": accepted, "applied_sequence": applied,
        "data": list(data), "hal_status": struct.unpack_from("<i", frame, 40)[0],
    }
    if opcode == OPCODES["hello"] and status == 0 and phase == 0:
        result["discovery"] = {"gpio": bool(data[0] & 1), "pwm": bool(data[0] & 2),
                               "adc": bool(data[0] & 4), "touch": bool(data[0] & 8), "lease_ticks": data[1],
                               "tick_resolution_us": data[2], "adc_full_scale": data[3]}
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    enc = sub.add_parser("encode")
    enc.add_argument("opcode", choices=OPCODES)
    enc.add_argument("--session", type=lambda value: int(value, 0), default=0)
    enc.add_argument("--sequence", type=lambda value: int(value, 0), default=0)
    enc.add_argument("--arg", type=lambda value: int(value, 0), default=0)
    dec = sub.add_parser("decode")
    dec.add_argument("hex_frame")
    args = parser.parse_args()
    try:
        if args.command == "encode":
            print(request(args.opcode, args.session, args.sequence, args.arg).hex())
        else:
            print(json.dumps(reply(bytes.fromhex(args.hex_frame)), indent=2))
    except ValueError as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
