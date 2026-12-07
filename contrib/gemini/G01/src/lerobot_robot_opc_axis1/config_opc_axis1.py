# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""Configuration dataclass for OpcAxis1Robot conforming to LeRobot RobotConfig."""

from __future__ import annotations

from dataclasses import dataclass
import math
from typing import Literal

from ._compat import RobotConfig


@RobotConfig.register_subclass("opc_axis1")
@dataclass(kw_only=True)
class OpcAxis1RobotConfig(RobotConfig):
    """Configuration for OpenPeripheralCore 1-axis LeRobot plugin."""

    axis_name: str = "axis0"
    unit: Literal["rad", "deg"] = "rad"
    direction: Literal[1, -1] = 1
    soft_min_rad: float = -1.5
    soft_max_rad: float = 1.5
    hard_min_rad: float = -math.pi
    hard_max_rad: float = math.pi
    max_torque_nm: float = 2.0
    max_velocity_rad_s: float = 4.0
    dt_s: float = 0.01
    command_timeout_s: float = 0.2
    observation_timeout_s: float = 0.2

    def __post_init__(self) -> None:
        super().__post_init__()
        if self.unit not in ("rad", "deg"):
            raise ValueError(f"Unsupported unit: {self.unit!r} (expected 'rad' or 'deg')")
        if self.direction not in (1, -1):
            raise ValueError(f"direction must be +1 or -1, got {self.direction!r}")
        if not (self.hard_min_rad < self.soft_min_rad < self.soft_max_rad < self.hard_max_rad):
            raise ValueError(
                "Limits must satisfy hard_min_rad < soft_min_rad < soft_max_rad < hard_max_rad"
            )
        if self.max_torque_nm <= 0.0 or self.max_velocity_rad_s <= 0.0 or self.dt_s <= 0.0:
            raise ValueError("max_torque_nm, max_velocity_rad_s, and dt_s must be positive")
        if self.command_timeout_s <= 0.0 or self.observation_timeout_s <= 0.0:
            raise ValueError("command_timeout_s and observation_timeout_s must be positive")
