# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""OpenPeripheralCore 1-axis LeRobot third-party Robot plugin."""

from ._compat import (
    USING_UPSTREAM_LEROBOT,
    DeviceAlreadyConnectedError,
    DeviceNotConnectedError,
    Robot,
    RobotConfig,
)
from .backend import (
    AxisBackend,
    AxisCommand,
    AxisState,
    HardLimitError,
    StaleCommandError,
    StaleObservationError,
)
from .config_opc_axis1 import OpcAxis1RobotConfig
from .motor_model import MotorModelParams, SimulatedAxisBackend
from .opc_axis1 import OpcAxis1Robot
from .recorder import EpisodeStep, record_episode, replay_episode

__all__ = [
    "AxisBackend",
    "AxisCommand",
    "AxisState",
    "DeviceAlreadyConnectedError",
    "DeviceNotConnectedError",
    "EpisodeStep",
    "HardLimitError",
    "MotorModelParams",
    "OpcAxis1Robot",
    "OpcAxis1RobotConfig",
    "Robot",
    "RobotConfig",
    "SimulatedAxisBackend",
    "StaleCommandError",
    "StaleObservationError",
    "USING_UPSTREAM_LEROBOT",
    "record_episode",
    "replay_episode",
]
