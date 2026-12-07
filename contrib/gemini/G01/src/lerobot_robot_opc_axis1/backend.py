# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""Thin Python<->C serialization boundary and backend Protocol for 1-axis control."""

from __future__ import annotations

from dataclasses import dataclass
import struct
from typing import Protocol, runtime_checkable

CMD_MAGIC = 0x4F504331  # "OPC1"
STATE_MAGIC = 0x4F505331  # "OPS1"
PROTOCOL_VERSION = 1

# Command flags (bitmask)
CMD_FLAG_ENABLE = 0x01
CMD_FLAG_HOLD = 0x02
CMD_FLAG_SAFE_STOP = 0x04

# State fault flags (bitmask)
FAULT_NONE = 0x00
FAULT_HARD_LIMIT = 0x01
FAULT_CMD_TIMEOUT = 0x02
FAULT_DISCONNECTED = 0x04

# Fixed-size little-endian wire formats for direct C struct interoperability.
# AxisCommand: magic(u32), version(u16), flags(u16), seq(u32), timestamp_ns(i64),
#              target_pos_rad(f64), max_torque_nm(f64) -> 36 bytes
_CMD_STRUCT = struct.Struct("<IHHIqdd")
# AxisState:   magic(u32), version(u16), fault_flags(u16), seq(u32), timestamp_ns(i64),
#              pos_rad(f64), vel_rad_s(f64), torque_nm(f64) -> 44 bytes
_STATE_STRUCT = struct.Struct("<IHHIqddd")


class HardLimitError(ValueError):
    """Raised when a commanded target exceeds hard mechanical limits."""


class StaleCommandError(TimeoutError):
    """Raised when a command timestamp is older than the allowed timeout."""


class StaleObservationError(TimeoutError):
    """Raised when a backend state timestamp is older than the allowed timeout."""


@dataclass(frozen=True)
class AxisCommand:
    """SI-unit 1-axis command crossing the Python/C boundary."""

    seq: int
    timestamp_ns: int
    target_pos_rad: float
    max_torque_nm: float
    flags: int = CMD_FLAG_ENABLE

    def pack(self) -> bytes:
        return _CMD_STRUCT.pack(
            CMD_MAGIC,
            PROTOCOL_VERSION,
            self.flags & 0xFFFF,
            self.seq & 0xFFFFFFFF,
            int(self.timestamp_ns),
            float(self.target_pos_rad),
            float(self.max_torque_nm),
        )

    @classmethod
    def unpack(cls, payload: bytes) -> AxisCommand:
        if len(payload) != _CMD_STRUCT.size:
            raise ValueError(f"Invalid command frame size: {len(payload)} != {_CMD_STRUCT.size}")
        magic, version, flags, seq, ts_ns, pos_rad, max_torque = _CMD_STRUCT.unpack(payload)
        if magic != CMD_MAGIC or version != PROTOCOL_VERSION:
            raise ValueError(f"Invalid command header: magic=0x{magic:08x}, version={version}")
        return cls(
            seq=seq,
            timestamp_ns=ts_ns,
            target_pos_rad=pos_rad,
            max_torque_nm=max_torque,
            flags=flags,
        )


@dataclass(frozen=True)
class AxisState:
    """SI-unit 1-axis observation crossing the C/Python boundary."""

    seq: int
    timestamp_ns: int
    pos_rad: float
    vel_rad_s: float
    torque_nm: float
    fault_flags: int = FAULT_NONE

    def pack(self) -> bytes:
        return _STATE_STRUCT.pack(
            STATE_MAGIC,
            PROTOCOL_VERSION,
            self.fault_flags & 0xFFFF,
            self.seq & 0xFFFFFFFF,
            int(self.timestamp_ns),
            float(self.pos_rad),
            float(self.vel_rad_s),
            float(self.torque_nm),
        )

    @classmethod
    def unpack(cls, payload: bytes) -> AxisState:
        if len(payload) != _STATE_STRUCT.size:
            raise ValueError(f"Invalid state frame size: {len(payload)} != {_STATE_STRUCT.size}")
        magic, version, faults, seq, ts_ns, pos, vel, torque = _STATE_STRUCT.unpack(payload)
        if magic != STATE_MAGIC or version != PROTOCOL_VERSION:
            raise ValueError(f"Invalid state header: magic=0x{magic:08x}, version={version}")
        return cls(
            seq=seq,
            timestamp_ns=ts_ns,
            pos_rad=pos,
            vel_rad_s=vel,
            torque_nm=torque,
            fault_flags=faults,
        )


@runtime_checkable
class AxisBackend(Protocol):
    """Thin backend contract implemented by simulated or real C control bridges."""

    @property
    def is_connected(self) -> bool: ...

    def connect(self) -> None: ...

    def disconnect(self) -> None: ...

    def send_command_frame(self, frame: bytes) -> bytes:
        """Send serialized AxisCommand frame and return serialized AxisState frame."""
        ...

    def read_state_frame(self) -> bytes:
        """Read current serialized AxisState frame."""
        ...
