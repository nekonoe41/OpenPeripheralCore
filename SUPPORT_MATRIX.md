# Support and verification matrix

**OpenPeripheralCore v0.1.0 Development Preview**  
Source scope reviewed: 2026-12-08 (Asia/Tokyo). Historical build results below
retain their original scope; use the linked CI for the exact current commit.

This file is the current summary of target scope and validation. The source
contracts define behavior; a listed backend does not establish physical
qualification. Result updates must identify the tested source, command,
compiler, device family pack (DFP), and actual exit status.

## Six native HAL backends

| Key | Exact device | Compiler / DFP | Last recorded native vendor compile/link |
| --- | --- | --- | --- |
| `q35` | PIC18F56Q35 | XC8 4.00 / PIC18F-Q_DFP 1.30.487 | PASS |
| `ck` | dsPIC33CK256MP508 | XC-DSC 4.00 / dsPIC33CK-MP_DFP 1.16.521 | PASS |
| `ak` | dsPIC33AK128MC105 | XC-DSC 4.00 / dsPIC33AK-MC_DFP 1.6.272 | PASS |
| `jh` | PIC32CM2532JH01048 | XC32 6.00 / PIC32CM-JH_DFP 1.7.296 | PASS |
| `mc` | PIC32CM1216MC00048 | XC32 6.00 / PIC32CM-MC_DFP 1.5.244 | PASS |
| `gc` | PIC32CM5112GC00064 | XC32 6.00 / PIC32CM-GC00_DFP 1.0.27 | PASS |

Compile/link results were reproduced for all six targets in the earlier preview.
The initial public snapshot also passed [all six vendor CI jobs](https://github.com/nekonoe41/OpenPeripheralCore/actions/runs/47483566020).
Use the [current vendor CI](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml)
and [host CI](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml)
for exact-commit results. Historical results are not proof for later commits.

Run `python3 tools/mcu.py gate KEY` from the repository root after configuring
the exact compiler and DFP. A passing gate records compile/link evidence under
`build/KEY/`. It does not establish electrical behavior, performance equivalence,
or hardware-in-the-loop (HIL) success. See [verification](docs/verification.md).

### Additional exact compiler checks

Normal Port Extender builds `mc`, `mc-eval`, `ck`, `ck-eval`, `ak`, and `ak106`
compiled and linked successfully. Actual migrated applications `f446-mc`,
`l476-mc`, and `g474-ck` also compiled and linked successfully. These are build
results; physical execution remains `HIL_NOT_RUN`.

## Physical boards and exact-device eligibility

These mappings come from the checked-in [board index](boards/index.json) and
[profiles](boards/profiles/).

| Native target | Evaluation hardware | Mounted device | Physical result | Exact-device HIL eligibility |
| --- | --- | --- | --- | --- |
| PIC18F56Q35 | EV55P36A | PIC18F56Q35 | HIL_NOT_RUN | Exact device; measurement still required |
| dsPIC33CK256MP508 | DM330030 | dsPIC33CK256MP508 | HIL_NOT_RUN | Exact device; measurement still required |
| dsPIC33AK128MC105 | EV74H48A + EV02G02A | dsPIC33AK128MC106 | HIL_NOT_RUN | EXACT_HIL_BLOCKED: different MCU/package |
| PIC32CM2532JH01048 | EV29G58A | PIC32CM5164JH01048 | HIL_NOT_RUN | EXACT_HIL_BLOCKED: different memory SKU |
| PIC32CM1216MC00048 | EV15N46A | PIC32CM1216MC00048 | HIL_NOT_RUN | Exact device; board pin confirmation remains |
| PIC32CM5112GC00064 | EV17V75A | PIC32CM5112GC00100 | HIL_NOT_RUN | EXACT_HIL_BLOCKED: 100-pin board, 64-pin target |

An official board with a related MCU can help investigate family behavior.
It cannot close the exact target's HIL gate. Preserve the actual package,
voltage, wiring, board revision, and image hash in any future measurement record.

## Experimental Port Extenders

| Implementation | Scope | Current boundary |
| --- | --- | --- |
| Normal Port Extender | Shared GPIO/PWM/ADC service; MC, CK, and AK bindings | Experimental; HIL_NOT_RUN |
| Normal MC106 board binding | dsPIC33AK128MC106 on EV74H48A + EV02G02A | Separate experimental board image; HIL_NOT_RUN; not MC105 qualification |
| Q35 managed Port Extender | CPU-managed validation, communication lease, and outputs | Separate protocol/image; HIL_NOT_RUN |
| Q35 hardware-only SPI/DMA mailbox | Minimal hardware data path | Separate framing and safety guarantees; HIL_NOT_RUN |
| Q35 R3 CPU-less research | Model and reference RTL for zero CPU after boot initialization | Resource screen FAIL; historical direct RB0-to-CLB route invalid; alternative routing/image BLOCKED; HIL_NOT_RUN |

### Q35 R3 reproduced results

| Check | Result |
| --- | --- |
| Python model and deployment regressions | 11 tests PASS, including a deterministic 20,000-frame invalid corpus and rejection of the invalid legacy MOSI route |
| DFP device-isolation fixtures | 4 tests PASS |
| Icarus Verilog 12.0 | Engine and raw SPI testbenches PASS |
| Source/model/RTL boundary verifier | 51 checks PASS |
| Exact PIC18F56Q35 DFP 1.30.487 token scan | 22 symbols and 7 capability families PASS |
| XC8 4.00 boundary compile/link | PASS; HEX side effect removed; no complete hardware engine built |
| Yosys 0.52 / ABC 0.52 generic resource screen | FAIL: engine 229 LUT / 111 FF; top 237 LUT / 164 FF |
| Physical MOSI routing | Historical RB0-to-CLBINxPPS direct route invalid; alternative route BLOCKED_UNRESOLVED |
| Official CLB fit/routing and generated image | BLOCKED |
| Flashable-image request | Rejected as expected |
| Physical board | HIL_NOT_RUN |

The generic engine estimate exceeds the existing screen's 128-element reference
budget. This is not official device placement/routing or proof that all
alternative designs are impossible. The failing screen remains part of the
experiment. [Reproduce the checks](experimental/q35-cpu-less/README.md).

## Peripheral Fabric and Touch source update

The December 8 source update adds the following independently scoped modules.
The public [Peripheral Fabric workflow](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/peripheral-fabric.yml)
records Linux/Windows replay results by commit. Host test counts describe the
suite, not device qualification. The standard public host workflow also exercises
the updated local I/O and Touch mock suite.

| Module / exact profile | Checked-in validation | Target / physical boundary |
| --- | --- | --- |
| Portable CAN FD / ISO-TP | 206,822 C checks; Linux sanitizer; lengths 1..1500 and independent vectors | No exact-device CAN image, driver completion mapping, or physical bus result |
| TC18 RCP over CAN FD | Differential complete-PDU/event/state traces for three configurations against whole-PDU FIFO delivery | No gPTP replacement, real I/O backend, measured latency or full protocol certification |
| CK MCC CAN adapter | 428 Host checks against two pinned official interface headers | CK header/API evidence only; AK needs its own exact driver gate |
| Independent Linux CAN peer | 16 required bidirectional comparisons with kernel ISO-TP over verified vcan | Virtual bus only; unavailable prerequisites are BLOCKED |
| Virtual EEPROM | 20 transactions / 57 checks of the unchanged external TC18 model | No physical SPI/I2C slave, product-level EEPROM emulation or target firmware |
| Ultrasonic ToF | Seven integer reference tests | No acquisition chain, physical distance result, target speedup or RAM claim |
| Resource budget | Ten exact-arithmetic tests; capacity/reservation/core ownership explicit | Analytical necessary bounds, not measured WCET, linker fit or schedulability |
| CK native Touch: dsPIC33CK256MP508 | Original adapters; buttons/slider/wheel source profiles; Host mocks | Vendor Touch 4.4.0 acquired separately; current public native-Touch vendor build NOT_RUN; HIL_NOT_RUN |
| AK512 native Touch: dsPIC33AK512MPS506 | Original adapters; buttons/slider/wheel source profiles; Host mocks | Separate from AK128 native HAL; current public native-Touch vendor build NOT_RUN; HIL_NOT_RUN |
| External MTCH2120 on CK | Independent I2C driver, clock/error tests and image source | Physical device, wiring, noise and sensing behavior NOT_RUN |

The public evaluation packer keeps its existing three ordinary GPIO/PWM/ADC image
profiles. Native Touch firmware and vendor payloads are not added to that bundle.
Provider initialization and vendor acquisition calls are not proven bounded;
Host checks do not establish calibration, position accuracy, startup WCET or
electrical sensing. See the [Touch guide](experimental/normal-port-extender/touch/EVALUATION_JA.md).

Archived FOC Lean proofs cover pinned pre-inverse-Clarke-fix machine words and a
separate EtherCAT transition model. They do not certify newly linked corrected
firmware or physical PWM safety. See the [exact proof boundary](docs/AK512_FOC_LAN9253_LEAN4.md).

## Environments and evidence

| Environment | Intended use | Verification boundary |
| --- | --- | --- |
| Linux + Python 3.10+ + C11 GCC/Clang | Host, mock, technical assessment, and vendor gates | Record results for the current candidate |
| Windows + Python 3.10+ + C11 GCC/Clang | Host, mock, and technical assessment | [Host CI by commit](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml); native Windows vendor tools NOT_RUN |
| Linux or WSL + Bash | Vendor bootstrap scripts | Requires separate vendor downloads and their terms |
| Icarus Verilog / Yosys + ABC | Optional CPU-less RTL/resource work | Tool versions and failed resource results must be retained |

`PASS` applies only to the named check on its recorded inputs.
`NOT_RUN`, `BLOCKED`, and `FAIL` must remain distinct. A skipped CI job is not a
successful check. The [HAL contract](docs/contracts/HAL_CONTRACT.md) and
[migration profiles](docs/migration/ARM_MIGRATION.md) describe supported semantics.
