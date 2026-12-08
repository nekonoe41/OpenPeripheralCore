# Repository map

[Home](../README.md) · [Documentation](README.md) · [Experimental projects](../experimental/README.md)

OpenPeripheralCore contains a native peripheral contract, exact-device backends,
source-migration adapters, offline technical assessment, and explicitly
experimental services. Use [SUPPORT_MATRIX](../SUPPORT_MATRIX.md) for current
validation status rather than inferring support from a directory name.

## Responsibilities

| Path | Responsibility |
| --- | --- |
| [include/mcu_hal/](../include/mcu_hal/) | Portable API and semantic contract |
| [src/core/](../src/core/) | MCU-independent algorithms |
| [targets/](../targets/) | Exact-device registers, pins, clocks, startup, bindings, and target-specific experiments |
| [compat/cmsis-driver/](../compat/cmsis-driver/), [compat/stm32-hal/](../compat/stm32-hal/) | Thin source-migration adapters calling the native contract |
| [examples/migration/](../examples/migration/) | Controlled migration fixtures and actual migrated application surfaces |
| [migration/](../migration/) | Offline assessment rules, schemas, and test corpus |
| [experimental/](../experimental/) | Shared experimental services and their entry guides |
| [experimental/peripheral-fabric/](../experimental/peripheral-fabric/) | Portable CAN FD transport, TC18 integration fixtures and independent virtual CAN checks |
| [experimental/virtual-device/](../experimental/virtual-device/), [experimental/ultrasonic-tof/](../experimental/ultrasonic-tof/) | Host device-model and numerical references |
| [rtl/](../rtl/) | Selected Q35 CPU-less reference RTL |
| [authority/](../authority/) | Machine-readable support and protocol facts |
| [boards/](../boards/) | Device/board identity, pin authority, and HIL eligibility |
| [tests/](../tests/), [harness/mcu_hal/](../harness/mcu_hal/) | Host, register-mock, compatibility, assessment, and experiment checks |
| [tools/](../tools/) | Build, validation, report, and packaging entry points |
| [docs/](./) | Contracts, engineering guides, provenance, and publication policy |
| [.github/workflows/](../.github/workflows/) | Public hosted validation workflows |

## Main entry points

`tools/mcu.py` runs native host/mock checks and exact vendor builds.
`tools/migration_accelerator.py` assesses source and generates technical reports.
The [development guide](DEVELOPMENT.md) and [verification guide](verification.md)
describe prerequisites and commands.

The [normal Port Extender](../experimental/normal-port-extender/README.md) owns
a shared service and protocol; exact-device bindings remain under `targets/`.
Its [Touch profiles](../experimental/normal-port-extender/touch/EVALUATION_JA.md)
add independent acquisition adapters with separately obtained vendor inputs.
The [Peripheral Fabric CAN FD service](../experimental/peripheral-fabric/README.md)
has a different transport/protocol from the 48-byte local I/O service. The shared
name groups experiments; it does not imply an integrated discovery or routing runtime.
The Q35 [managed](q35-managed-port-extender.md),
[hardware mailbox](q35-hardware-mailbox.md), and
[R3 CPU-less research](../experimental/q35-cpu-less/README.md) are separate
implementations. Their protocols, runtime CPU use, and validation evidence are
not interchangeable.

## Source and generated output

The distributed source tree is self-contained for host checks and does not
require inherited Git history. Keep generated firmware, reports, evidence,
downloaded packs/toolchains, and caches under ignored build/local paths.

Move a file only after checking imports, include paths, test discovery, board
profiles, packaging lists, and documentation links. A more compact directory
tree alone is not a reason to break existing interfaces.

Use [CONTRIBUTING](../CONTRIBUTING.md) for review policy and
[PUBLICATION](PUBLICATION.md) for approved snapshot updates.
