# OpenPeripheralCore

![OpenPeripheralCore — portable MCU peripherals and migration](docs/assets/peripheral-core-logo-core-bridge.svg)

**Portable peripherals. Precise contracts. More from every MCU.**

[![Host checks](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml)
[![Exact vendor compilers](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml)
[![Peripheral Fabric](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/peripheral-fabric.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/peripheral-fabric.yml)

**Development Preview** · [日本語](README.ja.md) · [Documentation](docs/README.md) · [Support matrix](SUPPORT_MATRIX.md) · [Changelog](CHANGELOG.md)

OpenPeripheralCore is a portable C foundation for MCU peripherals, application
migration, and distributed I/O experiments. A single semantic contract connects
exact-device Microchip backends with STM32 HAL and CMSIS-Driver source adapters.
Offline assessment helps identify migration work before changing an application.

**Peripheral Fabric** is the project's experimental family of local I/O services,
CAN FD transport, virtual-device fixtures, and resource analysis. These modules
help move work closer to peripherals while keeping device and transport
assumptions explicit. They are separate building blocks, with their own protocols
and validation boundaries.

The project is ready for source evaluation and contribution. **Physical hardware
validation remains `HIL_NOT_RUN`.** Host tests, exact vendor builds, and formal
models provide different evidence; the [support matrix](SUPPORT_MATRIX.md) records
what each result establishes.

## Start with your application

| Goal | Available source | Evidence and next step |
| --- | --- | --- |
| Reuse peripheral code across MCUs | [Native HAL contract](docs/contracts/HAL_CONTRACT.md) and six exact-device backends | Host semantics, register mocks, and vendor compiler gates; check each target's supported subset |
| Move an STM32 or CMSIS application | [Source adapters](docs/migration/ARM_MIGRATION.md), [offline assessor](MIGRATION_ACCELERATOR.md), and [migrated examples](examples/migration/actual/README.md) | Supported source subset; board, interrupt, DMA, and timing behavior still require review |
| Add local GPIO, PWM, ADC, or Touch | [Peripheral Fabric I/O guide](experimental/normal-port-extender/START_HERE_JA.md) and [Touch profiles](experimental/normal-port-extender/touch/EVALUATION_JA.md) | Host checks and exact-device build profiles; vendor Touch payloads acquired separately |
| Carry existing RCP messages over CAN FD | [Peripheral Fabric CAN FD](experimental/peripheral-fabric/README.md) | Portable transport, TC18 differential tests, MCC interface mock, and independent Linux virtual CAN peer; target image and physical CAN remain open |
| Exercise a simulated peripheral | [Virtual EEPROM fixture](experimental/virtual-device/README.md) | Unmodified external TC18 model tested on Host; no physical SPI/I2C slave |
| Explore ultrasonic signal processing | [Integer ToF correlation reference](experimental/ultrasonic-tof/README.md) | Host numerical reference; acquisition, target firmware, and distance measurement remain open |
| Check a proposed processing budget | [Fabric resource screening](docs/PERIPHERAL_FABRIC_RESOURCES.md) | Per-core cycles, explicit RAM budgets, and serialization lower bounds; not measured WCET or latency |
| Investigate motor control and formal methods | [AK512 FOC + LAN9253](docs/AK512_FOC_LAN9253_LEAN4.md) | Current-source tests and archived fixed-binary proofs have separate scopes |
| Explore work after CPU initialization | [Q35 CPU-less research](experimental/q35-cpu-less/README.md) | Model and reference RTL; resource screen fails and deployable routing/image remain blocked |

## One contract, explicit device ownership

`include/mcu_hal/` defines portable behavior. `src/core/` contains independent
algorithms. `targets/` owns exact-device registers, clocks, pin mapping, startup,
and board bindings. Compatibility adapters call this same contract rather than
implementing another driver stack. See the [repository map](docs/REPOSITORY_MAP.md).

The native surface covers GPIO, SPI, I2C, ADC, PWM, monotonic time, watchdog,
Touch, and experimental control interfaces. Availability is target-specific.
Unsupported behavior fails explicitly. Synchronous transfers use a monotonic
whole-operation deadline; I2C address/error conventions and SPI chip-select
ownership remain part of the contract.

STM32 `_IT` support uses a service-driven queue. `_DMA` requires a reviewed,
registered target executor; polling is never presented as DMA. Source adaptation
does not establish STM32 binary ABI or hardware timing equivalence.

## Try the source without hardware

Clone this repository or unpack a source snapshot. From its root, use **Python
3.10+** and **C11 GCC or Clang** on `PATH`:

```sh
python3 tools/mcu.py smoke
python3 tools/verify_normal_port_extender.py
python3 tools/migration_accelerator.py self-test
python3 -m unittest discover -s tests/host -p test_fabric_budget.py -v
python3 -m unittest discover -s experimental/ultrasonic-tof -p 'test_*.py' -v
```

On Windows, use `python` when `python3` is unavailable. `CC` selects the compiler.
The core host checks need no vendor SDK or Git history. Generated output belongs
under `build/`. Linux and Windows host jobs are visible in [CI](https://github.com/nekonoe41/OpenPeripheralCore/actions).

The [CAN FD guide](experimental/peripheral-fabric/README.md) adds a standalone C99
transport test and tests against pinned external TC18/MCC inputs. Its Linux peer
test requires an isolated **virtual CAN** interface. Vendor bootstrap scripts
target Linux or WSL; native Windows vendor builds need separate evidence.

### Assess an existing project offline

```sh
python3 tools/migration_accelerator.py customer-report PATH_TO_PROJECT --out build/migration-report
```

The historical `customer-report` command produces a sanitized technical report.
Assessment runs locally, uploads no source, and does not rewrite the application.
It reports supported API surfaces, adaptation work, and missing evidence. Static
fit is not proof of memory, electrical, safety, or timing suitability. Read the
[assessment guide](docs/MIGRATION_ACCELERATOR.md) for its scope.

## Six native target backends

| Key | Exact device | Compiler family |
| --- | --- | --- |
| `q35` | PIC18F56Q35 | XC8 |
| `ck` | dsPIC33CK256MP508 | XC-DSC |
| `ak` | dsPIC33AK128MC105 | XC-DSC |
| `jh` | PIC32CM2532JH01048 | XC32 |
| `mc` | PIC32CM1216MC00048 | XC32 |
| `gc` | PIC32CM5112GC00064 | XC32 |

Install the exact compiler and device family pack separately, then run
`python3 tools/mcu.py gate KEY`. Pinned versions, board identities, and evidence
are in the [support matrix](SUPPORT_MATRIX.md). The MC106 board binding and
AK512MPS506 Touch/FOC images are separate experimental configurations; a related
board cannot qualify a different exact device.

## Peripheral Fabric: current scope

**Local I/O.** The existing Normal Port Extender provides a bounded 48-byte SPI
service for GPIO/PWM/ADC. Reviewed source profiles add CK and AK512
buttons/slider/wheel and an external MTCH2120 path. See the
[I/O protocol](experimental/normal-port-extender/README.md),
[Touch protocol](experimental/normal-port-extender/touch/PROTOCOL.md), and
[vendor dependency notice](experimental/normal-port-extender/touch/NOTICE_MICROCHIP_TOUCH_JA.md).

**CAN FD transport.** Complete TC18 RCP PDUs retain their upper-layer bytes while
the lower port uses a bounded ISO-TP CAN FD profile: one configured physical
peer, 11- or 29-bit identifiers, and up to 1500 bytes per PDU. Client core and
message generation are reused; the client's transport port also changes.
Automatic discovery, gPTP replacement, target drivers, and physical timing are
outside the implemented profile. See the [integration contract](experimental/peripheral-fabric/docs/RCP_OVER_CAN_FD.md).

**Local sensing and simulation.** The virtual EEPROM fixture and integer ToF
reference are executable Host assets. Resource screening helps reject infeasible
designs early. None establishes an MCU performance improvement or a complete
sensor product.

## Control and verification research

The AK512MPS506 experiment combines a Q15 FOC core with LAN9253 EtherCAT access
and state transitions. Archived Lean 4 proofs cover modeled PWM register
postconditions for pinned machine words from the **pre-inverse-Clarke-fix ELF**,
plus a separate EtherCAT transition model. They do not certify the current
corrected firmware, physical pin non-overlap, or motor safety. The
[detailed guide](docs/AK512_FOC_LAN9253_LEAN4.md) preserves the exact boundary.

The [contribution lab](contrib/gemini/README.md) contains individually scoped
validation experiments. The [Q35 R3 experiment](experimental/q35-cpu-less/README.md)
retains its negative result: the generic resource screen fails, official routing
and an executable complete image remain blocked, and hardware testing is unrun.
Research results do not expand the supported-target matrix automatically.

## Contribute and use

[Development](docs/DEVELOPMENT.md) · [Verification](docs/verification.md) ·
[Contributing](CONTRIBUTING.md) · [Roadmap](ROADMAP.md) · [Security](SECURITY.md)

Original project material uses [Apache License 2.0](LICENSE). Existing component
notices remain in force; separately acquired compilers, packs, and vendor
libraries retain their own terms. Read [NOTICE](NOTICE),
[third-party provenance](docs/THIRD_PARTY.md), and the
[snapshot publication policy](docs/PUBLICATION.md).
