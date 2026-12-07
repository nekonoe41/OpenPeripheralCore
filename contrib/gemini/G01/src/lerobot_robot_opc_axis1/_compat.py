# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""LeRobot Robot/RobotConfig compatibility layer.

Uses upstream `lerobot` classes directly when installed; otherwise provides a
minimal contract-identical shim matching huggingface/lerobot@56d1c5b1829b.
"""

from __future__ import annotations

import abc
from dataclasses import dataclass
from pathlib import Path
from typing import Any, ClassVar

RobotAction = dict[str, Any]
RobotObservation = dict[str, Any]

try:  # pragma: no cover - exercised when upstream lerobot is installed
    from lerobot.robots.config import RobotConfig
    from lerobot.robots.robot import Robot
    from lerobot.utils.errors import DeviceAlreadyConnectedError, DeviceNotConnectedError

    USING_UPSTREAM_LEROBOT = True
except ImportError:
    USING_UPSTREAM_LEROBOT = False

    class DeviceNotConnectedError(ConnectionError):
        """Exception raised when the device is not connected."""

        def __init__(self, message: str = "This device is not connected. Try calling `connect()` first."):
            self.message = message
            super().__init__(self.message)

    class DeviceAlreadyConnectedError(ConnectionError):
        """Exception raised when the device is already connected."""

        def __init__(self, message: str = "This device is already connected. Try not calling `connect()` twice."):
            self.message = message
            super().__init__(self.message)

    @dataclass(kw_only=True)
    class RobotConfig(abc.ABC):
        """Minimal shim of lerobot.robots.config.RobotConfig (draccus.ChoiceRegistry)."""

        id: str | None = None
        calibration_dir: Path | None = None
        _registry: ClassVar[dict[str, type[RobotConfig]]] = {}

        def __post_init__(self) -> None:
            pass

        @classmethod
        def register_subclass(cls, name: str):
            def decorator(subcls: type[RobotConfig]) -> type[RobotConfig]:
                cls._registry[name] = subcls
                subcls._choice_name = name  # type: ignore[attr-defined]
                return subcls

            return decorator

        @classmethod
        def get_choice_name(cls, subcls: type[RobotConfig]) -> str:
            return getattr(subcls, "_choice_name", subcls.__name__)

        @property
        def type(self) -> str:
            return self.get_choice_name(self.__class__)

    class Robot(abc.ABC):
        """Minimal shim of lerobot.robots.robot.Robot."""

        config_class: type[RobotConfig]
        name: str
        supports_command_hold: bool = False
        supports_position_hold: bool = False

        def __init__(self, config: RobotConfig):
            self.robot_type = self.name
            self.id = config.id
            self.calibration_dir = config.calibration_dir or (Path.home() / ".cache" / "lerobot" / "robots" / self.name)
            self.calibration_fpath = self.calibration_dir / f"{self.id}.json"
            self.calibration: dict[str, Any] = {}

        def hold(self) -> None:
            raise NotImplementedError(f"{self.name} does not implement command hold")

        def __enter__(self):
            self.connect()
            return self

        def __exit__(self, exc_type, exc_value, traceback) -> None:
            self.disconnect()

        @property
        @abc.abstractmethod
        def observation_features(self) -> dict[str, Any]: ...

        @property
        @abc.abstractmethod
        def action_features(self) -> dict[str, Any]: ...

        @property
        @abc.abstractmethod
        def is_connected(self) -> bool: ...

        @abc.abstractmethod
        def connect(self, calibrate: bool = True) -> None: ...

        @property
        @abc.abstractmethod
        def is_calibrated(self) -> bool: ...

        @abc.abstractmethod
        def calibrate(self) -> None: ...

        @abc.abstractmethod
        def configure(self) -> None: ...

        @abc.abstractmethod
        def get_observation(self) -> RobotObservation: ...

        @abc.abstractmethod
        def send_action(self, action: RobotAction) -> RobotAction: ...

        @abc.abstractmethod
        def disconnect(self) -> None: ...
