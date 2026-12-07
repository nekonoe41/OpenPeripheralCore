# Copyright 2026 OpenPeripheralCore Contributors
# Licensed under the Apache License, Version 2.0.
"""Minimal JSONL episode recorder and replayer for 1-axis LeRobot plugins."""

from __future__ import annotations

from dataclasses import asdict, dataclass
import json
from pathlib import Path
from typing import Iterable

from ._compat import Robot, RobotAction, RobotObservation


@dataclass(frozen=True)
class EpisodeStep:
    step: int
    requested_action: RobotAction
    sent_action: RobotAction
    observation: RobotObservation


def record_episode(
    robot: Robot,
    actions: Iterable[RobotAction],
    output_path: Path,
) -> list[EpisodeStep]:
    """Execute actions on robot, record sent actions and observations to JSONL."""
    steps: list[EpisodeStep] = []
    output_path.parent.mkdir(parents=True, exist_ok=True)
    with output_path.open("w", encoding="utf-8") as fh:
        for idx, req in enumerate(actions):
            sent = robot.send_action(req)
            obs = robot.get_observation()
            rec = EpisodeStep(step=idx, requested_action=dict(req), sent_action=dict(sent), observation=dict(obs))
            steps.append(rec)
            fh.write(json.dumps(asdict(rec), sort_keys=True) + "\n")
    return steps


def replay_episode(robot: Robot, input_path: Path) -> list[EpisodeStep]:
    """Replay recorded sent_action sequence from JSONL on robot and collect observations."""
    replayed: list[EpisodeStep] = []
    with input_path.open("r", encoding="utf-8") as fh:
        for line in fh:
            row = json.loads(line)
            sent = robot.send_action(row["sent_action"])
            obs = robot.get_observation()
            replayed.append(
                EpisodeStep(
                    step=int(row["step"]),
                    requested_action=dict(row["sent_action"]),
                    sent_action=dict(sent),
                    observation=dict(obs),
                )
            )
    return replayed
