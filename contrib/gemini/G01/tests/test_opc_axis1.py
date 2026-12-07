# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""Unit and integration tests for OpenPeripheralCore G01 LeRobot 1-axis plugin."""

from __future__ import annotations

import importlib
import importlib.metadata
import math
from pathlib import Path

import pytest

from lerobot_robot_opc_axis1 import (
    AxisBackend,
    AxisCommand,
    AxisState,
    DeviceAlreadyConnectedError,
    DeviceNotConnectedError,
    HardLimitError,
    MotorModelParams,
    OpcAxis1Robot,
    OpcAxis1RobotConfig,
    SimulatedAxisBackend,
    StaleCommandError,
    StaleObservationError,
    record_episode,
    replay_episode,
)


class FakeClock:
    """Deterministic monotonic nanosecond clock for timeout/stale tests."""

    def __init__(self, start_ns: int = 1_000_000_000):
        self.now_ns = start_ns

    def __call__(self) -> int:
        return self.now_ns

    def advance_ms(self, ms: float) -> None:
        self.now_ns += int(ms * 1_000_000)


def test_lerobot_plugin_discovery_and_features_before_connect() -> None:
    dist = importlib.metadata.distribution("lerobot_robot_opc_axis1")
    assert dist.metadata["Name"].startswith("lerobot_robot_")

    cfg = OpcAxis1RobotConfig(id="bench_axis0")
    assert cfg.type == "opc_axis1"
    device_cls_name = cfg.__class__.__name__.removesuffix("Config")
    assert getattr(importlib.import_module("lerobot_robot_opc_axis1"), device_cls_name) is OpcAxis1Robot

    robot = OpcAxis1Robot(cfg)
    assert not robot.is_connected
    assert robot.observation_features == {"axis0.pos": float, "axis0.vel": float, "axis0.torque": float}
    assert robot.action_features == {"axis0.pos": float}


def test_motor_model_does_not_echo_command_and_converges_with_limits() -> None:
    clock = FakeClock()
    cfg = OpcAxis1RobotConfig(id="sim0", max_torque_nm=1.5, max_velocity_rad_s=2.5, dt_s=0.01)
    robot = OpcAxis1Robot(cfg, clock_ns=clock)
    with robot:
        assert robot.is_connected and robot.is_calibrated
        sent = robot.send_action({"axis0.pos": 1.0})
        assert sent["axis0.pos"] == pytest.approx(1.0)
        obs1 = robot.get_observation()
        # Must NOT echo commanded 1.0 rad immediately; physical inertia limits first-step motion.
        assert 0.0 < obs1["axis0.pos"] < 0.05
        assert obs1["axis0.pos"] != pytest.approx(1.0, abs=0.5)

        max_seen_vel = abs(obs1["axis0.vel"])
        max_seen_torque = abs(obs1["axis0.torque"])
        for _ in range(250):
            clock.advance_ms(10)
            robot.send_action({"axis0.pos": 1.0})
            obs = robot.get_observation()
            max_seen_vel = max(max_seen_vel, abs(obs["axis0.vel"]))
            max_seen_torque = max(max_seen_torque, abs(obs["axis0.torque"]))

        assert max_seen_torque <= cfg.max_torque_nm + 1e-9
        assert max_seen_vel <= cfg.max_velocity_rad_s + 1e-9
        assert obs["axis0.pos"] == pytest.approx(1.0, abs=0.02)
        assert abs(obs["axis0.vel"]) < 0.05


def test_unit_conversion_deg_and_sign_inversion() -> None:
    clock = FakeClock()
    backend = SimulatedAxisBackend(MotorModelParams(dt_s=0.01), clock_ns=clock)
    cfg = OpcAxis1RobotConfig(
        id="deg_inv",
        unit="deg",
        direction=-1,
        soft_min_rad=-2.0,
        soft_max_rad=2.0,
        hard_min_rad=-math.pi,
        hard_max_rad=math.pi,
    )
    robot = OpcAxis1Robot(cfg, backend=backend, clock_ns=clock)
    with robot:
        sent = robot.send_action({"axis0.pos": 90.0})
        assert sent["axis0.pos"] == pytest.approx(90.0)
        for _ in range(300):
            clock.advance_ms(10)
            robot.send_action({"axis0.pos": 90.0})
        obs = robot.get_observation()
        raw_state = AxisState.unpack(backend.read_state_frame())
        # User sees +90 deg while physical backend moved to -pi/2 rad due to direction=-1.
        assert obs["axis0.pos"] == pytest.approx(90.0, abs=1.5)
        assert raw_state.pos_rad == pytest.approx(-math.pi / 2, abs=0.03)


def test_soft_limit_clamp_hard_limit_reject_and_invalid_inputs() -> None:
    clock = FakeClock()
    cfg = OpcAxis1RobotConfig(id="lim", soft_min_rad=-1.0, soft_max_rad=1.0, hard_min_rad=-2.0, hard_max_rad=2.0)
    robot = OpcAxis1Robot(cfg, clock_ns=clock)
    with robot:
        # Soft limit exceeded (within hard limit) -> clamped and returned as actual sent action.
        sent_pos = robot.send_action({"axis0.pos": 1.6})
        assert sent_pos["axis0.pos"] == pytest.approx(1.0)
        sent_neg = robot.send_action({"axis0.pos": -1.8})
        assert sent_neg["axis0.pos"] == pytest.approx(-1.0)

        # Hard limit exceeded -> rejected with HardLimitError.
        with pytest.raises(HardLimitError):
            robot.send_action({"axis0.pos": 2.1})
        with pytest.raises(HardLimitError):
            robot.send_action({"axis0.pos": -2.5})

        # Non-finite or missing key -> rejected.
        with pytest.raises(ValueError):
            robot.send_action({"axis0.pos": float("nan")})
        with pytest.raises(ValueError):
            robot.send_action({"axis0.pos": float("inf")})
        with pytest.raises(KeyError):
            robot.send_action({"wrong.pos": 0.1})

    with pytest.raises(ValueError):
        OpcAxis1RobotConfig(soft_min_rad=1.0, soft_max_rad=0.5)


def test_disconnect_safe_state_and_post_disconnect_rejection() -> None:
    clock = FakeClock()
    backend = SimulatedAxisBackend(clock_ns=clock)
    robot = OpcAxis1Robot(OpcAxis1RobotConfig(id="disc"), backend=backend, clock_ns=clock)

    # Operations before connect are rejected.
    with pytest.raises(DeviceNotConnectedError):
        robot.get_observation()
    with pytest.raises(DeviceNotConnectedError):
        robot.send_action({"axis0.pos": 0.1})

    robot.connect()
    with pytest.raises(DeviceAlreadyConnectedError):
        robot.connect()

    robot.send_action({"axis0.pos": 0.5})
    robot.hold()
    robot.disconnect()

    assert not robot.is_connected
    assert backend.safe_stopped is True
    with pytest.raises(DeviceNotConnectedError):
        robot.send_action({"axis0.pos": 0.2})
    with pytest.raises(DeviceNotConnectedError):
        robot.get_observation()
    with pytest.raises(DeviceNotConnectedError):
        robot.hold()


def test_stale_command_and_stale_observation_timeout() -> None:
    clock = FakeClock()
    backend = SimulatedAxisBackend(
        MotorModelParams(command_timeout_ns=100_000_000), clock_ns=clock
    )
    cfg = OpcAxis1RobotConfig(id="stale", command_timeout_s=0.1, observation_timeout_s=0.1)
    robot = OpcAxis1Robot(cfg, backend=backend, clock_ns=clock)

    with robot:
        # Command with timestamp older than 100 ms -> rejected at robot boundary.
        stale_ts = clock() - 150_000_000
        with pytest.raises(StaleCommandError):
            robot.send_action({"axis0.pos": 0.3, "timestamp_ns": stale_ts})

        # Backend boundary also independently rejects stale frames.
        stale_frame = AxisCommand(seq=99, timestamp_ns=stale_ts, target_pos_rad=0.3, max_torque_nm=1.0).pack()
        with pytest.raises(StaleCommandError):
            backend.send_command_frame(stale_frame)

        # Fresh observation succeeds, then advancing clock past observation_timeout_s fails.
        robot.send_action({"axis0.pos": 0.2})
        _ = robot.get_observation()
        clock.advance_ms(150)
        with pytest.raises(StaleObservationError):
            robot.get_observation()


def test_binary_frame_serialization_and_protocol_boundary() -> None:
    cmd = AxisCommand(seq=7, timestamp_ns=123456789, target_pos_rad=0.75, max_torque_nm=1.8)
    raw_cmd = cmd.pack()
    assert len(raw_cmd) == 36
    assert AxisCommand.unpack(raw_cmd) == cmd

    st = AxisState(seq=7, timestamp_ns=123456999, pos_rad=0.12, vel_rad_s=0.34, torque_nm=0.56)
    raw_st = st.pack()
    assert len(raw_st) == 44
    assert AxisState.unpack(raw_st) == st

    with pytest.raises(ValueError):
        AxisCommand.unpack(b"short")
    with pytest.raises(ValueError):
        AxisState.unpack(b"\x00" * 44)

    assert isinstance(SimulatedAxisBackend(), AxisBackend)


def test_record_and_replay_episode_reproducibility(tmp_path: Path) -> None:
    episode_file = tmp_path / "axis1_episode.jsonl"
    actions = [{"axis0.pos": 0.4}] * 15 + [{"axis0.pos": 1.8}] * 15 + [{"axis0.pos": -0.3}] * 15

    clock_rec = FakeClock()
    cfg = OpcAxis1RobotConfig(id="rec", soft_min_rad=-1.2, soft_max_rad=1.2)
    with OpcAxis1Robot(cfg, clock_ns=clock_rec) as robot_rec:
        recorded = record_episode(robot_rec, actions, episode_file)

    assert len(recorded) == len(actions)
    assert recorded[15].sent_action["axis0.pos"] == pytest.approx(1.2)  # soft-clamped
    assert recorded[0].observation["axis0.pos"] != pytest.approx(0.4, abs=0.2)

    clock_rep = FakeClock()
    with OpcAxis1Robot(cfg, clock_ns=clock_rep) as robot_rep:
        replayed = replay_episode(robot_rep, episode_file)

    assert len(replayed) == len(recorded)
    for rec, rep in zip(recorded, replayed, strict=True):
        assert rep.sent_action["axis0.pos"] == pytest.approx(rec.sent_action["axis0.pos"])
        assert rep.observation["axis0.pos"] == pytest.approx(rec.observation["axis0.pos"])
        assert rep.observation["axis0.vel"] == pytest.approx(rec.observation["axis0.vel"])
