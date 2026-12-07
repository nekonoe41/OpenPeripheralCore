# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""Public 2nd-order rigid-body + PD motor model implementing AxisBackend."""

from __future__ import annotations

from dataclasses import dataclass
import math
import time
from typing import Callable

from ._compat import DeviceAlreadyConnectedError, DeviceNotConnectedError
from .backend import (
    CMD_FLAG_ENABLE,
    CMD_FLAG_HOLD,
    CMD_FLAG_SAFE_STOP,
    FAULT_CMD_TIMEOUT,
    FAULT_DISCONNECTED,
    FAULT_HARD_LIMIT,
    FAULT_NONE,
    AxisCommand,
    AxisState,
    StaleCommandError,
)


@dataclass(frozen=True)
class MotorModelParams:
    """Physical parameters for the 1-axis 2nd-order PD-controlled motor."""

    inertia_kg_m2: float = 0.02
    damping_nm_s_rad: float = 0.05
    kp_nm_per_rad: float = 12.0
    kd_nm_s_per_rad: float = 0.8
    max_torque_nm: float = 2.0
    max_velocity_rad_s: float = 4.0
    hard_min_rad: float = -math.pi
    hard_max_rad: float = math.pi
    dt_s: float = 0.01
    substeps: int = 10
    command_timeout_ns: int = 200_000_000  # 200 ms


class SimulatedAxisBackend:
    """2nd-order motor simulator behind the binary AxisBackend boundary.

    Integrates J * d(omega)/dt = tau - b * omega with torque & velocity limits
    so commanded positions never pass through directly as observations.
    """

    def __init__(
        self,
        params: MotorModelParams | None = None,
        clock_ns: Callable[[], int] | None = None,
        initial_pos_rad: float = 0.0,
    ):
        self.params = params or MotorModelParams()
        self._clock_ns = clock_ns or time.monotonic_ns
        self._connected = False
        self._seq = 0
        self._pos_rad = float(initial_pos_rad)
        self._vel_rad_s = 0.0
        self._torque_nm = 0.0
        self._fault_flags = FAULT_DISCONNECTED
        self._last_state_ts_ns = 0
        self.safe_stopped = True

    @property
    def is_connected(self) -> bool:
        return self._connected

    def connect(self) -> None:
        if self._connected:
            raise DeviceAlreadyConnectedError("SimulatedAxisBackend is already connected.")
        self._connected = True
        self._fault_flags = FAULT_NONE
        self.safe_stopped = False
        self._last_state_ts_ns = self._clock_ns()

    def disconnect(self) -> None:
        self._connected = False
        self._torque_nm = 0.0
        self._vel_rad_s = 0.0
        self._fault_flags = FAULT_DISCONNECTED
        self.safe_stopped = True
        self._last_state_ts_ns = self._clock_ns()

    def _require_connected(self) -> None:
        if not self._connected:
            raise DeviceNotConnectedError("SimulatedAxisBackend is not connected.")

    def _build_state(self) -> AxisState:
        return AxisState(
            seq=self._seq,
            timestamp_ns=self._last_state_ts_ns,
            pos_rad=self._pos_rad,
            vel_rad_s=self._vel_rad_s,
            torque_nm=self._torque_nm,
            fault_flags=self._fault_flags,
        )

    def send_command_frame(self, frame: bytes) -> bytes:
        self._require_connected()
        cmd = AxisCommand.unpack(frame)
        now_ns = self._clock_ns()
        if (now_ns - cmd.timestamp_ns) > self.params.command_timeout_ns:
            self._fault_flags |= FAULT_CMD_TIMEOUT
            self._torque_nm = 0.0
            self._last_state_ts_ns = now_ns
            raise StaleCommandError(
                f"Command seq={cmd.seq} expired: age={(now_ns - cmd.timestamp_ns) / 1e6:.1f} ms"
            )

        self._seq = cmd.seq
        if cmd.flags & CMD_FLAG_SAFE_STOP:
            self._torque_nm = 0.0
            self._vel_rad_s = 0.0
            self.safe_stopped = True
            self._last_state_ts_ns = now_ns
            return self._build_state().pack()

        target = self._pos_rad if (cmd.flags & CMD_FLAG_HOLD) else cmd.target_pos_rad
        torque_cap = min(self.params.max_torque_nm, max(0.0, cmd.max_torque_nm))
        enabled = bool(cmd.flags & (CMD_FLAG_ENABLE | CMD_FLAG_HOLD))
        self.safe_stopped = not enabled
        self._step_physics(target, torque_cap if enabled else 0.0)
        self._last_state_ts_ns = self._clock_ns()
        return self._build_state().pack()

    def _step_physics(self, target_pos_rad: float, torque_cap_nm: float) -> None:
        p = self.params
        sub_dt = p.dt_s / p.substeps
        fault = FAULT_NONE
        last_tau = 0.0

        for _ in range(p.substeps):
            raw_tau = p.kp_nm_per_rad * (target_pos_rad - self._pos_rad) - p.kd_nm_s_per_rad * self._vel_rad_s
            tau = max(-torque_cap_nm, min(torque_cap_nm, raw_tau))
            accel = (tau - p.damping_nm_s_rad * self._vel_rad_s) / p.inertia_kg_m2
            vel = self._vel_rad_s + accel * sub_dt
            vel = max(-p.max_velocity_rad_s, min(p.max_velocity_rad_s, vel))
            pos = self._pos_rad + vel * sub_dt

            if pos < p.hard_min_rad:
                pos = p.hard_min_rad
                vel = 0.0
                fault |= FAULT_HARD_LIMIT
            elif pos > p.hard_max_rad:
                pos = p.hard_max_rad
                vel = 0.0
                fault |= FAULT_HARD_LIMIT

            self._pos_rad = pos
            self._vel_rad_s = vel
            last_tau = tau

        self._torque_nm = last_tau
        self._fault_flags = fault

    def read_state_frame(self) -> bytes:
        self._require_connected()
        return self._build_state().pack()
