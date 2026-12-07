# dsPIC33AK512MPS506 FOC + LAN9253 EtherCAT (MCU_HAL) & Lean 4 Binary Verification

> The inverse-Clarke source fix changes newly linked firmware. The Lean 4 claims below apply to the previously pinned ELF/extracted bytes only; the corrected source and new linked image were not covered by those existing proofs.

Derived from the `dsPIC33AK512MPS506` EV17P63A touch profile (`targets/dspic33ak512mps506`).
Physical hardware-in-the-loop (HIL), inverter power stage, and EtherCAT bus timing remain `NOT_RUN`.


The historically named `verified_binary_zero_shoot_through` theorem checks the final modeled dead-time register values when a high-side override is released. It does not prove actual pin non-overlap, switching transients, or hardware shoot-through. The ESM result is a pure transition-model theorem, not execution of an EtherCAT device.

## Architecture
- **Portable MCU_HAL contracts**: `include/mcu_hal/foc.h`, `include/mcu_hal/ethercat.h`
- **Portable cores**: `src/core/foc_core.c` (Q15 Clarke/Park/PI/SVPWM), `src/core/lan9253_esc.c` (LAN9253 SPI Mode 0, indirect CSR, PRAM RxPDO/TxPDO, ESM)
- **Exact target**: `targets/dspic33ak512mps506/ak_foc_ethercat_{board.h,config_bits.c,hal.c,main.c}` (Timer1 2 us tick, PLL1 640 MHz VCO -> CLK5 PWM / CLK6 ADC, SPI1 Master, 3-phase HRPWM PG1..PG3, ADC1 CH0..CH2; ADC5/ITC left untouched for Touch)
- **Host integration test**: `tests/host/test_foc_lan9253.c` (PASS under `-Wall -Wextra -Werror -fsanitize=address,undefined`)

## Binary-Level Patch & Lean 4.36.0 Verification Diff

| Metric | Normal (`ak_foc_ethercat_normal`) | Verified (`ak_foc_ethercat_verified`) | Delta |
|---|---:|---:|---:|
| ELF size | `161,072 B` | `162,888 B` | `+1,816 B` |
| Intel HEX size / lines | `32,184 B` / 754 | `32,788 B` / 769 | `+604 B` / +15 lines |
| `0x0080191c` (`_mcu_hal_foc_hw_apply_pwm`) | Unchecked `PGxDC` stores | `bra 0x802cf0` + `neop` scrub | `115 / 118 B` patched |
| `.lean_gate` (`0x00802cf0`) | none | `208 B` executable Flash gate | `+208 B` |
| OP-path instructions | 19 | 44 | `+25` (~125 ns @ 200 MHz) |
| Lean 4 (`lake build`, 0 `sorry`) | **FAIL** (`normal_binary_violates_safety`) | **PASS** (`verified_binary_pwm_safety`, `verified_binary_zero_shoot_through`, `ethercat_esm_fail_closed`) | Standard axioms only |
