# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""LeRobot-compliant 1-axis Robot plugin for OpenPeripheralCore."""

from __future__ import annotations

import math
import time
from typing import Any, Callable

from ._compat import (
    DeviceAlreadyConnectedError,
    DeviceNotConnectedError,
    Robot,
    RobotAction,
    RobotObservation,
)
from .backend import (
    CMD_FLAG_ENABLE,
    CMD_FLAG_HOLD,
    CMD_FLAG_SAFE_STOP,
    AxisBackend,
    AxisCommand,
    AxisState,
    HardLimitError,
    StaleCommandError,
    StaleObservationError,
)
from .config_opc_axis1 import OpcAxis1RobotConfig
from .motor_model import MotorModelParams, SimulatedAxisBackend


class OpcAxis1Robot(Robot):
    """1-axis OpenPeripheralCore robot implementing the LeRobot Robot contract."""

    config_class = OpcAxis1RobotConfig
    name = "opc_axis1"
    supports_command_hold = True
    supports_position_hold = True

    def __init__(
        self,
        config: OpcAxis1RobotConfig,
        backend: AxisBackend | None = None,
        clock_ns: Callable[[], int] | None = None,
    ):
        super().__init__(config)
        self.config = config
        self._clock_ns = clock_ns or time.monotonic_ns
        self._cmd_timeout_ns = int(config.command_timeout_s * 1e9)
        self._obs_timeout_ns = int(config.observation_timeout_s * 1e9)
        self._seq = 0
        self._calibrated = False
        self._configured = False
        self._backend: AxisBackend = backend or SimulatedAxisBackend(
            params=MotorModelParams(
                max_torque_nm=config.max_torque_nm,
                max_velocity_rad_s=config.max_velocity_rad_s,
                hard_min_rad=config.hard_min_rad,
                hard_max_rad=config.hard_max_rad,
                dt_s=config.dt_s,
                command_timeout_ns=self._cmd_timeout_ns,
            ),
            clock_ns=self._clock_ns,
        )

    @property
    def _pos_key(self) -> str:
        return f"{self.config.axis_name}.pos"

    @property
    def _vel_key(self) -> str:
        return f"{self.config.axis_name}.vel"

    @property
    def _torque_key(self) -> str:
        return f"{self.config.axis_name}.torque"

    @property
    def observation_features(self) -> dict[str, Any]:
        return {self._pos_key: float, self._vel_key: float, self._torque_key: float}

    @property
    def action_features(self) -> dict[str, Any]:
        return {self._pos_key: float}

    @property
    def is_connected(self) -> bool:
        return self._backend.is_connected

    @property
    def is_calibrated(self) -> bool:
        return self._calibrated

    def connect(self, calibrate: bool = True) -> None:
        if self.is_connected:
            raise DeviceAlreadyConnectedError(f"{self} is already connected.")
        self._backend.connect()
        if calibrate and not self._calibrated:
            self.calibrate()
        self.configure()

    def calibrate(self) -> None:
        self._require_connected()
        self._calibrated = True

    def configure(self) -> None:
        self._require_connected()
        self._configured = True

    def _require_connected(self) -> None:
        if not self.is_connected:
            raise DeviceNotConnectedError(f"{self} is not connected.")

    def _to_backend_rad(self, user_pos: float) -> float:
        rad = math.radians(user_pos) if self.config.unit == "deg" else float(user_pos)
        return rad * self.config.direction

    def _from_backend_rad(self, backend_rad: float) -> float:
        signed = backend_rad * self.config.direction
        return math.degrees(signed) if self.config.unit == "deg" else signed

    def get_observation(self) -> RobotObservation:
        self._require_connected()
        state = AxisState.unpack(self._backend.read_state_frame())
        now_ns = self._clock_ns()
        if (now_ns - state.timestamp_ns) > self._obs_timeout_ns:
            raise StaleObservationError(
                f"Observation seq={state.seq} expired: age={(now_ns - state.timestamp_ns) / 1e6:.1f} ms"
            )
        return {
            self._pos_key: self._from_backend_rad(state.pos_rad),
            self._vel_key: self._from_backend_rad(state.vel_rad_s),
            self._torque_key: state.torque_nm * self.config.direction,
        }

    def send_action(self, action: RobotAction) -> RobotAction:
        self._require_connected()
        if self._pos_key not in action:
            raise KeyError(f"Missing required action key: {self._pos_key!r}")
        raw_val = float(action[self._pos_key])
        if not math.isfinite(raw_val):
            raise ValueError(f"Non-finite position command rejected: {raw_val!r}")

        now_ns = self._clock_ns()
        cmd_ts_ns = int(action["timestamp_ns"]) if "timestamp_ns" in action else now_ns
        if (now_ns - cmd_ts_ns) > self._cmd_timeout_ns:
            raise StaleCommandError(
                f"Command expired before dispatch: age={(now_ns - cmd_ts_ns) / 1e6:.1f} ms"
            )

        target_rad = self._to_backend_rad(raw_val)
        if target_rad < self.config.hard_min_rad or target_rad > self.config.hard_max_rad:
            raise HardLimitError(
                f"Command {target_rad:.4f} rad exceeds hard limits "
                f"[{self.config.hard_min_rad:.4f}, {self.config.hard_max_rad:.4f}]"
            )

        clamped_rad = max(self.config.soft_min_rad, min(self.config.soft_max_rad, target_rad))
        self._seq += 1
        cmd = AxisCommand(
            seq=self._seq,
            timestamp_ns=cmd_ts_ns,
            target_pos_rad=clamped_rad,
            max_torque_nm=self.config.max_torque_nm,
            flags=CMD_FLAG_ENABLE,
        )
        self._backend.send_command_frame(cmd.pack())
        return {self._pos_key: self._from_backend_rad(clamped_rad)}

    def hold(self) -> None:
        self._require_connected()
        self._seq += 1
        cmd = AxisCommand(
            seq=self._seq,
            timestamp_ns=self._clock_ns(),
            target_pos_rad=0.0,
            max_torque_nm=self.config.max_torque_nm,
            flags=CMD_FLAG_HOLD,
        )
        self._backend.send_command_frame(cmd.pack())

    def disconnect(self) -> None:
        if not self.is_connected:
            return
        try:
            self._seq += 1
            safe_cmd = AxisCommand(
                seq=self._seq,
                timestamp_ns=self._clock_ns(),
                target_pos_rad=0.0,
                max_torque_nm=0.0,
                flags=CMD_FLAG_SAFE_STOP,
            )
            self._backend.send_command_frame(safe_cmd.pack())
        finally:
            self._backend.disconnect()
