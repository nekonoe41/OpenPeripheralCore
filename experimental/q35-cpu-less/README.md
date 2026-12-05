# Q35 runtime CPU-less Port Extender research

[日本語](README.ja.md) · [Protocol and architecture](../../docs/q35-true-cpu-less-r3.md)

This is an **experimental model and reference RTL** included in OpenPeripheralCore
v0.1.0 Development Preview. It targets PIC18F56Q35 / EV55P36A. The design goal is
zero runtime CPU after initialization: hardware validates complete SPI frames,
commits outputs, manages the communication lease, and handles PWM/ADC events.
Boot-time initialization still uses the CPU.

**A deployable Q35 implementation is blocked.** The generic resource screen fails,
the exact-device CLB image and peripheral bridges are unfinished, and physical
validation is `HIL_NOT_RUN`. No flashable CPU-less firmware is included.
The historical direct RB0-to-`CLBINxPPS` MOSI route is invalid for this device;
an alternative physical route remains unresolved. See the
[routing correction](../../docs/q35-true-cpu-less-r3.md#clb-resource-discipline).

## Snapshot verification

The following results were reproduced for the v0.1.0 candidate on Linux:

| Check | Result and scope |
| --- | --- |
| Python behavioral and deployment tests | 11 tests passed, including a deterministic 20,000-frame invalid corpus and rejection of the invalid legacy MOSI route |
| DFP device-isolation tests | 4 synthetic-fixture tests passed; unrelated devices cannot supply missing capability tokens |
| RTL simulation | Engine and raw SPI testbenches passed using Icarus Verilog 12.0 |
| Source and deployment-boundary checks | 51 checks passed when run with behavioral and RTL tests |
| Exact-device DFP token scan | Passed for PIC18F-Q DFP 1.30.487: 22 symbols and 7 capability families, read only from PIC18F56Q35 files |
| Exact-device boundary compile/link | Passed with XC8 4.00 and PIC18F-Q DFP 1.30.487; generated HEX side effect removed by the build script |
| Generic resource screen | **Failed** with Yosys 0.52 / ABC 0.52: engine 229 four-input LUTs and 111 flip-flops; full top 237 LUTs and 164 flip-flops |
| Official exact-device CLB fit/routing and generated image | Blocked; no verified generated image is present |
| Physical board verification | `HIL_NOT_RUN` |

The generic engine result exceeds the verifier's 128-element reference budget.
It is an engineering estimate, not a Microchip place-and-route result or proof
that every alternative implementation is impossible. The failing resource gate
is retained so future changes can be measured honestly.

The internal architecture revision remains R3 (`0.3.0-prehil`); this is distinct
from the OpenPeripheralCore package version.

## Run locally

Run commands from the repository root. Python 3.10 or later is sufficient for the
model, isolation fixtures, and source checks. On Windows, use `python` in place
of `python3` if that is how Python is installed.

```sh
python3 tests/host/test_q35_true_cpu_less_r3_final.py
python3 tests/host/test_q35_true_cpu_less_r3_dfp.py
python3 tools/verify_q35_true_cpu_less_r3.py
```

Install Icarus Verilog so `iverilog` and `vvp` are on `PATH`, then run:

```sh
python3 tools/verify_q35_true_cpu_less_r3.py --run-tests
```

With Yosys and its ABC companion on `PATH`, reproduce the known failed resource
screen. This command currently exits nonzero and writes resource evidence:

```sh
python3 tools/verify_q35_true_cpu_less_r3.py --run-yosys --output build/q35-true-cpu-less-r3/resource-evidence.json
```

The deployment check also **must fail** for this preview:

```sh
python3 tools/verify_q35_true_cpu_less_r3.py --require-flashable
```

The exact-compiler boundary script is
`tools/build_q35_true_cpu_less_r3_boundary.py`. It requires a separately installed
XC8 toolchain and the exact PIC18F-Q DFP through `XC8_ROOT` and
`PIC18F_Q_DFP_ROOT`. Its output is only a safe integration-boundary compile;
the script deletes the compiler's HEX side effect. That result cannot establish
that the complete hardware protocol engine fits or operates on the device.

## Source layout

- The selected RTL consists of `q35_true_cpu_less_r3_engine_v2.sv`,
  `q35_true_cpu_less_r3_spi_frontend.sv`, and `q35_true_cpu_less_r3_top_v2.sv`
  in `rtl/`.
- The behavioral model is `tools/q35_true_cpu_less_r3_model.py`.
- `authority/q35-true-cpu-less-r3-build-manifest.json` identifies the final
  inputs. Its superseded-file list is historical metadata; those old inputs are
  intentionally omitted from this snapshot.
- The exact-device boundary code is under
  `targets/pic18f56q35/experimental/`.

The managed Port Extender and the hardware-only SPI/DMA endpoint have different
runtime and framing guarantees. Their measurements must not be used as evidence
that this R3 design has passed its remaining gates.
