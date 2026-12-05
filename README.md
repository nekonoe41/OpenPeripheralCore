# OpenPeripheralCore

![OpenPeripheralCore — portable MCU HAL, migration and CPU-less peripheral research](docs/assets/peripheral-core-logo-core-bridge.svg)

[![Host checks](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml) [![Exact vendor compilers](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml)

**v0.1.0 Development Preview** · [日本語](README.ja.md) · [Documentation](docs/README.md) · [Support matrix](SUPPORT_MATRIX.md)

OpenPeripheralCore is a portable C peripheral contract with exact-device
Microchip backends, STM32 HAL and CMSIS-Driver source-migration adapters, and
offline technical migration assessment. It also includes experimental Port
Extenders, including a Q35 runtime CPU-less model and reference RTL.

The project makes target assumptions and unsupported behavior explicit. This
preview is intended for engineering evaluation and contribution. Physical
hardware validation is `HIL_NOT_RUN`; host tests and vendor compilation have
separate meanings. See the [support matrix](SUPPORT_MATRIX.md) for current
candidate results and board restrictions.

## What is included

| Area | Purpose | Start here |
| --- | --- | --- |
| Native HAL | GPIO, SPI, I2C, ADC, PWM, watchdog, and monotonic-time contracts | [HAL contract](docs/contracts/HAL_CONTRACT.md) |
| Source migration | Thin STM32 HAL and CMSIS-Driver adapters using the same native backends | [Migration architecture](docs/migration/ARM_MIGRATION.md) |
| Technical assessment | Offline source scanning, adaptation findings, static target fit, and reports | [Migration Accelerator](MIGRATION_ACCELERATOR.md) |
| Normal Port Extender | Experimental GPIO/PWM/ADC service and exact-device evaluation bindings | [Protocol and builds](experimental/normal-port-extender/README.md) |
| Q35 CPU-less research | Behavioral model, reference RTL, adversarial tests, and fail-closed deployment checks | [English](experimental/q35-cpu-less/README.md) / [日本語](experimental/q35-cpu-less/README.ja.md) |

The native contract owns peripheral semantics. Compatibility adapters translate
supported names, types, address conventions, callbacks, and errors; exact-device
code owns registers, clocks, pin mapping, and startup.

## Run from a source snapshot

Unpack the source ZIP or clone the repository, then open its root directory.
The host suite runs without Git history, a vendor SDK, or hardware. Install
Python **3.10 or later** and a **C11 GCC or Clang** compiler on `PATH`; select a
different compiler with `CC` if needed. On Windows, use `python` where your
installation does not provide `python3`.

```sh
python3 tools/mcu.py smoke
python3 tools/migration_accelerator.py self-test
python3 -m unittest discover -s tests/migration_accelerator -v
python3 tools/verify_normal_port_extender.py
```

These commands exercise portable semantics, target register mocks, compatibility
adapters, assessment behavior, and the experimental service. Generated output
belongs under `build/`. Read [verification](docs/verification.md) for focused
checks, exact-compiler gates, and the evidence each result establishes.

Linux and Windows are the intended host environments. The vendor bootstrap
scripts are Bash scripts for Linux or WSL. Native Windows vendor-tool execution
and hardware access require their own recorded verification; a Linux result
does not establish them.

## Evaluate a migration offline

To produce a sanitized technical report for an existing source directory:

```sh
python3 tools/migration_accelerator.py customer-report PATH_TO_PROJECT --out build/migration-report
```

The historical `customer-report` command name selects sanitized output. The
assessment runs locally, does not upload source, and does not rewrite the input
project. It identifies supported API surfaces, adaptation work, and missing
evidence. Its bundled rules and target profiles define the analysis.

A positive assessment is a static engineering result. Clocks, board ownership,
interrupt behavior, DMA execution, memory, timing, and electrical behavior still
need review and measurement. Empty or insufficient input must not become a
positive project recommendation. The [full guide](docs/MIGRATION_ACCELERATOR.md)
explains detailed reports, explicit path inclusion, and interpretation.

Checked-in examples cover STM32F446RET6 and STM32L476RGT6 migration to
PIC32CM1216MC00048, and STM32G474RET6 migration to dsPIC33CK256MP508.
Their vendor builds are separate from the assessor's predictions.

## Six native target backends

| CLI key | Exact device | Compiler |
| --- | --- | --- |
| `q35` | PIC18F56Q35 | XC8 |
| `ck` | dsPIC33CK256MP508 | XC-DSC |
| `ak` | dsPIC33AK128MC105 | XC-DSC |
| `jh` | PIC32CM2532JH01048 | XC32 |
| `mc` | PIC32CM1216MC00048 | XC32 |
| `gc` | PIC32CM5112GC00064 | XC32 |

Install the compiler and matching device family pack separately. With the
environment configured, run an exact-device gate, for example:

```sh
python3 tools/mcu.py gate q35
```

The [support matrix](SUPPORT_MATRIX.md) lists the pinned compiler/pack versions,
results, and evaluation boards. The extra MC106 Port Extender board binding is
an experimental configuration; it does not change the six native HAL targets
or validate MC105 hardware.

## CPU-less research status

The Q35 R3 experiment specifies zero CPU activity **after initialization**.
Boot initialization uses the CPU. Python tests and both RTL testbenches pass,
and the exact XC8 integration boundary compiles. The generic Yosys resource
screen **fails**: the engine maps to 229 four-input LUTs and 111 flip-flops
against a 128-element reference budget; the full top maps to 237 LUTs and
164 flip-flops.

The historical direct RB0-to-CLB input route is invalid; an alternative physical
route, official CLB fit, and a verified generated image remain unresolved.
Flashable-image checks intentionally reject this snapshot. This is
research material, with commands and limitations documented
[alongside the experiment](experimental/q35-cpu-less/README.md).

## Semantics that matter

Synchronous operations use one whole-operation deadline from a bound monotonic
clock. Native I2C uses unshifted seven-bit addresses and repeated START.
Software-owned SPI chip select is restored on error paths. Unsupported behavior
returns an explicit error.

STM32 `_IT` support uses a service-driven queue. DMA requires a reviewed
target-specific executor. Multi-pin GPIO compatibility does not imply an atomic
port update; sequential access is an explicit opt-in. These distinctions are
part of the [documented migration profiles](docs/migration/ARM_MIGRATION.md).

## Contributing and releases

Bug reports, feature proposals, and requests for additional MCUs are welcome in
[Issues](https://github.com/nekonoe41/OpenPeripheralCore/issues).
Pull requests require maintainer review before merging; include reproducible
commands and separate host, compiler, and hardware results.
See [CONTRIBUTING](CONTRIBUTING.md) and [SECURITY](SECURITY.md).

Published updates use manually reviewed snapshots, Semantic Versioning,
[CHANGELOG](CHANGELOG.md), and GitHub Releases. See the
[roadmap](ROADMAP.md) and [publication process](docs/PUBLICATION.md).

## License

Copyright 2026 nekonoe41. Original project material is licensed under
[Apache License 2.0](LICENSE). Preserve [NOTICE](NOTICE) and the
[third-party attributions](docs/THIRD_PARTY.md). Vendor tools are installed
separately; this project does not imply vendor endorsement.
