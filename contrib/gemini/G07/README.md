# G07: Q35 CPU-less R3 Area Screening (Isolated Package)

- Base SHA: `6b85fc881be6e0ef342c7c45079e2e3eb599ad07`
- Referenced Draft PR #1 (`opt/v0.2-core-compat-clb`) SHA: `1cb1091f5d308b532c8bfa0c5b39dc091cf4ac4a`
- Deployment status: `BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE` (generic Yosys 4-LUT/FF screening only; official Microchip CLB Synthesizer fit and physical MOSI routing are unverified).

## Orthogonal Area Reductions (Non-overlapping with PR #1)

PR #1 (`794b6f1`) already implements:
1. Bit-serial RX removing `rx_shift` (8-bit FF)
2. Residual-zero CRC-8/ATM removing `rx_crc_match` (1-bit FF)
3. Merging `lease_active` into `output_enabled` and compressing `tx_status_snapshot` to 5 bits with shared byte 3/5 and `logical_gpio_out = accepted_gpio`
4. Folding `tx_crc` into the shared `response_byte` TX MUX

G07 retains the base byte-assembled RX path (`rx_shift`), explicit `rx_crc_match`, and independent `lease_active` FF, and introduces five non-overlapping reductions in `rtl/q35_true_cpu_less_r3_engine_v2_g07.sv`:
1. **G07-1 (Volatile-only status snapshot, -4 FF)**: Snapshot only `adc_valid` and `pwm_busy` (2 FF); read `output_enabled`, `lease_active`, `comm_error_sticky`, and `lease_expired_sticky` live (invariant across any non-aborted frame).
2. **G07-2 (Bit-first TX MUX + feedback-zero `tx_crc` shift-out)**: Replace byte-first 64:1 MUX with bit-first per-byte selection and gate `tx_crc` feedback to 0 during byte 7 so `tx_crc` shifts out MSB-first via `tx_crc[7]`.
3. **G07-3 (Shared single 8-bit RX/CRC equality comparator)**: Time-share one 8-bit comparator across bytes 0 (`COMMAND_MAGIC`), 2 (`flags[7:2]==0`), 5 (`PROTOCOL_VERSION`), 6 (`reserved==0`), and 7 (`rx_crc`).
4. **G07-4 (1-bit incremental PWM-change detector)**: Reuse TX `bit4` (`accepted_pwm[7 - bit_idx]`) during byte 4 to detect `staged_pwm != accepted_pwm` serially into a 1-bit flag (`staged_pwm_diff`), removing the 8-bit parallel comparator.
5. **G07-5 (3-stage byte-serial staging chain + DFFE-friendly output commit factoring)**: Chain `staged_sequence <- staged_gpio <- staged_pwm <- assembled_rx_byte` under one enable on bytes 1/3/4, and factor `timeout_active || commit_valid` for clean `$_DFFE_*` inference on `accepted_gpio`/`accepted_pwm`.

## Reproduction

```sh
python3 contrib/gemini/G07/run_g07_screening.py
# Or use the exact engine file from a pinned public source archive:
python3 contrib/gemini/G07/run_g07_screening.py --pr1-engine /path/to/rtl/q35_true_cpu_less_r3_engine_v2.sv
```
