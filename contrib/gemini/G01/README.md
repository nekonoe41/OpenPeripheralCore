# OpenPeripheralCore G01: LeRobot 1-Axis Robot Plugin (`lerobot_robot_opc_axis1`)

## Upstream Specification & License
- **Upstream repository**: https://github.com/huggingface/lerobot
- **Pinned commit SHA**: `56d1c5b1829bb3f06e719f1bd80441bb117de77d` (`main`, 2026-12-03)
- **Upstream license**: Apache License 2.0 (`Apache-2.0`)
- **This package license**: Apache License 2.0 (`Apache-2.0`, matching OpenPeripheralCore)

Implements a candidate for LeRobot’s third-party `Robot` plugin discovery contract. The standalone tests use the fallback shim, not the real runtime:
- Distribution/import name starts with `lerobot_robot_` (`lerobot_robot_opc_axis1`) for `lerobot.utils.import_utils.register_third_party_plugins()`.
- `OpcAxis1RobotConfig` registers as `"opc_axis1"` via `@RobotConfig.register_subclass("opc_axis1")`.
- `OpcAxis1Robot` matches the `"Config"` suffix stripping rule of `make_device_from_device_class()`.
- Uses `lerobot.robots.robot.Robot`, `lerobot.robots.config.RobotConfig`, and `lerobot.utils.errors` when `lerobot` is installed, with a lightweight contract-identical fallback shim (`_compat.py`) for standalone/CI testing without ML dependencies.

## Thin Backend Boundary (for C Control Integration)
- `AxisBackend` (`Protocol`) exchanges fixed-size little-endian binary frames (`AxisCommand` / `AxisState` in `backend.py`) in SI units (`rad`, `rad/s`, `N*m`, monotonic `timestamp_ns`).
- `SimulatedAxisBackend` (`motor_model.py`) provides a public 2nd-order rigid-body + PD + torque/velocity-limited motor model that never echoes commands directly as observations.
- Real C control backends only need to implement `AxisBackend` over the same binary frame layout.

## Reproducing Tests (Isolated Environment)
```bash
python3 -m venv --without-pip /tmp/venv_g01
pip3 --python /tmp/venv_g01/bin/python install --quiet pytest setuptools wheel
pip3 --python /tmp/venv_g01/bin/python install --no-build-isolation --no-deps contrib/gemini/G01
/tmp/venv_g01/bin/python -m pytest -v contrib/gemini/G01/tests
```

## Unverified Scope
- Physical motor / MCU / EtherCAT HIL execution and real C controller FFI binding.
- End-to-end execution inside a full Python 3.12+ `lerobot[all]` / PyTorch runtime.
