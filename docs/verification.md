# Verification gates

For compiler installation and Windows/Linux boundaries, see
[development setup](DEVELOPMENT.md). The current candidate's scope and recorded
outcomes are summarized in [SUPPORT_MATRIX.md](../SUPPORT_MATRIX.md).

## Reproduce the public host checks

From the source root, with Python 3.10+ and GCC/Clang on PATH:

```sh
python3 -m pip install -r tests/ci/requirements.txt
python3 tools/mcu.py smoke
python3 tools/validate_arm_migration.py
python3 harness/mcu_hal/run.py --mode migration
python3 tools/run_pwm_contract.py
python3 tools/validate_board_profiles.py
python3 tools/verify_normal_port_extender.py
python3 tools/migration_accelerator.py self-test
python3 -m unittest discover -s tests/migration_accelerator -v
python3 -m unittest discover -s tests/release -v
python3 -m unittest discover -s tests/ci -v
python3 -m unittest discover -s tests/host -p 'test_q35_true_cpu_less_r3*.py' -v
python3 examples/migration/stm32-representative/run_trials.py --check
python3 examples/migration/actual/validate_migrations.py
```

On Windows, use `python` if that is the installed launcher and set `CC=gcc` or
`CC=clang` for a matching toolchain. Shell bootstrap and `bash -n` checks use
Bash; physical hardware is outside this procedure.

On Linux, the normal Extender's AddressSanitizer/UBSan checks are:

```sh
ASAN_OPTIONS=detect_leaks=0 python3 tools/verify_normal_port_extender.py --sanitize
```

With Icarus Verilog installed, run the CPU-less model/RTL reference checks:

```sh
python3 tools/verify_q35_true_cpu_less_r3.py --run-tests
```

The separate Yosys resource screen currently fails the experimental budget.
Do not turn that failure into a passed hardware or deployable-firmware claim.
See the [CPU-less guide](../experimental/q35-cpu-less/README.md).

CI runs the host matrix on Linux/Windows and the exact vendor builds on Linux.
Public workflow execution will only be established by real runs after the
candidate is approved and published. All host and vendor build commands here
operate on software artifacts; none authorize programming a connected board.

## Portable, migration, and target-static gates

| Gate | Evidence | Required result |
|---|---|---|
| C0 | host C compiler, warnings as errors | portable core and all mocks pass |
| C1 | native semantic tests | time, ADC math, SPI/I2C ownership/error contracts pass |
| C2 | ARM migration contract | CMSIS-Driver + STM32 blocking tests and examples compile |
| C3 | machine-readable authority | migration, DFP, and board profiles validate |
| C4 | target semantic verifier | exact target/family static checks pass |
| C5 | target register mock | success, timeout, cleanup, repeated START, and errors pass |
| C6 | exact vendor compiler + matching DFP | compile and link native + both migration front ends |
| C7 | ELF/HEX + JSON evidence | non-empty, source/authority hashes recorded |

The exact target matrix is:

| Label | Device | Vendor gate |
|---|---|---|
| `q35` | PIC18F56Q35 | XC8 4.00 + PIC18F-Q_DFP 1.30.487 |
| `ck` | dsPIC33CK256MP508 | XC-DSC 4.00 + dsPIC33CK-MP_DFP 1.16.521 |
| `ak` | dsPIC33AK128MC105 | XC-DSC 4.00 + dsPIC33AK-MC_DFP 1.6.272 |
| `jh` | PIC32CM2532JH01048 | XC32 6.00 + PIC32CM-JH_DFP 1.7.296 |
| `mc` | PIC32CM1216MC00048 | XC32 6.00 + PIC32CM-MC_DFP 1.5.244 |
| `gc` | PIC32CM5112GC00064 | XC32 6.00 + PIC32CM-GC00_DFP 1.0.27 |

Focused migration commands:

```bash
python3 tools/mcu.py arm-compat
python3 tools/validate_arm_migration.py
python3 harness/mcu_hal/run.py --mode migration
```

`python3 tools/mcu.py gate <target>` runs the complete smoke suite before the
real exact-device compiler gate. The compatibility sources are compiled and
linked in every vendor image; a host-only pass cannot satisfy C6.

## ARM compatibility authority

The following are static/source-compatibility claims only:

- CMSIS-Driver SPI 2.3, I2C 2.4, and GPIO 1.0 implemented profile
- synchronous callbacks before API return
- STM32 F4/G4/H7/L4 blocking source profile
- shifted STM32 I2C address conversion at the adapter boundary
- external-CS ownership for `SPI_NSS_SOFT`

The following remain outside the accepted profile unless separately proven:

- CMSIS-Driver Validation hardware suite
- interrupt and DMA timing equivalence
- ST binary ABI compatibility
- unsupported slave/advanced peripheral modes

## Exact-device and board authority

An exact-device gate requires an authoritative DFP, device header, linker
script, configuration-bit basis, and target pin/clock authority. A neighboring
device may support exploration but cannot satisfy C6/C7 for another target.

Evaluation-board identity is independent. A surrogate board cannot close an
exact-device HIL gate even when the family-level firmware runs.

## Hardware gates — intentionally open

| Gate | Evidence |
|---|---|
| H0 | flash/programmer connectivity and reset entry |
| H1 | package-pin continuity, pinmux/PPS, clocks, and voltage domains |
| H2 | GPIO levels/pulls/open-drain and reserved-pin ownership |
| H3 | SPI frequency, CPOL/CPHA, bit order, CS ownership, timeout cleanup |
| H4 | I2C pull-ups, repeated START, NACK/collision, recovery, waveform |
| H5 | ADC reference voltage, acquisition time, channel mapping, accuracy |
| H6 | WDT timeout/window/service/reset cause |
| H7 | PWM frequency/duty/alignment/polarity/update/stop/glitch behavior |
| H8 | CMSIS hardware validation fixtures and event timing |

Static, register-mock, source-migration, or vendor-compile evidence must never be
described as HIL-complete.
