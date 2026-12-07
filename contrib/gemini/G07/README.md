# G07: Q35 CPU-less R3 generic area screening

**The isolated engine meets the 128-BLE lower-bound screen in the pinned area flow. The oversampling top does not.** This remains an experimental implementation: `BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE`, with official Microchip mapping, physical pin routing, timing and HIL unverified. The generic count `max(LUT4, FF)` is a lower bound, not proof that LUTs, flip-flops, and routing pack together.

Reference RTL is the released public source from [OpenPeripheralCore `6b85fc8`](https://github.com/nekonoe41/OpenPeripheralCore/tree/6b85fc881be6e0ef342c7c45079e2e3eb599ad07); the comparison to [PR #1 snapshot `1cb1091`](https://github.com/nekonoe41/OpenPeripheralCore/tree/1cb1091f5d308b532c8bfa0c5b39dc091cf4ac4a) reads its exact engine file and checks its SHA-256. When running from the private snapshot, overlay this folder onto the pinned public snapshot: the private repository does not carry the unchanged reference SPI RTL.

## Change

- Sequence, GPIO and PWM are shifted into a common 24-bit bank only during their three slots. Format and CRC are checked serially, so the byte-assembly and separate CRC-match storage are unnecessary. The last CRC bit is still checked when sample and frame end coincide.
- The saturating count uses sticky full plus the low-bit overflow distinction. Enable and lease share one state because reset, timeout and accepted enable/disable change them together.
- TX keeps the prior delayed snapshot, byte order, CRC-8/ATM, aborted-frame CRC inversion, ADC and busy semantics, and unchanged serial front end. There is no extra response or apply cycle.

## Precision 3640 replay

Yosys **0.33** (`2584903a0`) with the exact checked-in ABC area script mapped every row below. Values are **LUT4 / FF / generic BLE lower bound**.

| Variant | Isolated engine | Oversampling top |
| --- | ---: | ---: |
| Original public reference | 219 / 111 / 219 | 219 / 164 / 219 |
| Draft PR #1 comparison | 156 / 101 / 156 | 163 / 154 / 163 |
| Submitted G07 | 144 / 108 / 144 | 149 / 161 / 161 |
| **Revised G07** | **126 / 99 / 126** | **133 / 152 / 152** |

This threshold is specific to the pinned tool and area script: default Yosys 0.33 maps the revised engine to 135 LUT4 / 99 FF and the top to 139 / 152. Default Yosys 0.71 maps the revised engine to 175 / 99 and top to 186 / 152. Do not interpret the changed generic mapping as a device result. The unchanged generic oversampling front end adds 53 FF; no synchronizer, ADC snapshot or other CDC-related storage was removed.

Icarus matched all engine outputs on **33,783** directed and deterministic comparisons and the raw-SPI top on **16,070** clock checks. The expanded engine regression includes one-bit corruptions at all 64 command bit positions, fixed-field corruptions with a valid CRC, near-limit lengths (61–70), both sample/end conventions, and 128 varied valid command payloads. Disabling the serial CRC error latch triggers a reference mismatch at the first bad-CRC transaction. This is bounded simulation, not a formal proof.

## Reproduce

Put Yosys 0.33, `iverilog` and `vvp` on PATH. Supply the verified PR #1 engine path or omit that argument when the pinned commit is available to local Git.

```sh
python3 contrib/gemini/G07/run_g07_screening.py \
  --pr1-engine /path/to/pinned/q35_true_cpu_less_r3_engine_v2.sv \
  --abc-script contrib/gemini/G07/area-4lut.abc \
  --max-engine-ble 128
```

Omit `--abc-script` and `--max-engine-ble` to record the default mapper's independent result. The threshold option checks only the engine and exits nonzero when its lower bound exceeds the requested limit. It does not mark the bare-metal device target deployable.

Inputs at this replay:

- PR #1 engine SHA-256: `dfeb6c9323a580c34dd5b3ecf93776d20a326ea3fb7a7acc034b62e02ccc71ff`.
- Revised G07 isolated engine SHA-256: `e02b752016dea3e24e108cab553e999db8e9e9a73ec63d2125cf451d19d9241d`.
- ABC area script SHA-256: `b7dda8028003b631b1a5eae2dc42bef080044c8995afd605a63fe900233e0adb`.
