# G02: Independent FOC Oracle & `mjbots/moteus` Comparison Report

## Resolution

The inverse-Clarke stage now treats 28378 as Q14 (approximately √3) before
the final division by two. G02 asserts all three phase duties and the V–W
span against independent math for positive and negative beta, a zero-beta
control, quarter-turns and mixed alpha/beta. The historical result below
describes the pinned pre-fix baseline. The exact-binary Lean 4 evidence in
`docs/AK512_FOC_LAN9253_LEAN4.md` describes an existing pinned ELF/PWM gate;
it is **not** a proof of the new FOC math or a newly linked target image.
No HIL is claimed.

## 1. Provenance & Licensing
- **Target Repo / Base SHA**: `https://github.com/nekonoe41/OpenPeripheralCore.git` @ `6b85fc881be6e0ef342c7c45079e2e3eb599ad07`
- **Target Under Test (unmodified)**: `src/core/foc_core.c`, `include/mcu_hal/foc.h`
- **Upstream Reference**: `https://github.com/mjbots/moteus`
  - **Pinned SHA**: `dfd74db65ce33b8e8a7bd9c37afc32e2ed7a1fe5`
  - **License**: Apache License 2.0 (`LICENSE` verified at repo root and file headers)
  - **Referenced Files**: `fw/foc.h`, `fw/math.h`, `fw/simple_pi.h`, `fw/bldc_servo_control.h`

## 2. Separated Comparison: Pure Math vs `moteus` Conventions

### A. Pure High-Precision Math (`Decimal` / `float64`) vs OpenPeripheralCore (`foc_core.c`)
| Stage | Agreement | Observed Difference & Cause |
| :--- | :--- | :--- |
| Clarke (`ia, ib`) | Match (within Q15) | Balanced assumption ($i_c=-i_a-i_b$). `18919/32768` vs $1/\sqrt{3}$ ($\Delta \approx 1.2\times 10^{-5}$); `>> 15` floors negative values by 1 LSB. |
| Park (`id, iq`) | Match at LUT nodes | At 256-step multiples: $\le 2$ LSB (`s_sin_q15[64]=32767 < 32768`). Between LUT nodes (e.g. `angle=128`): 8-bit uninterpolated LUT truncation causes up to $\sim 804$ LSB trig error (`iq=0` vs `-122.7` at `angle=128, ia=10000`). |
| `id_meas_q15` clamp | Diverges at extreme `ia, ib` | At `ia=ib=28000, theta=90deg`: `id=48496`, `id_meas_q15` clamps to `32767`, while `pi_step` receives unclamped `id`. |
| PI & Anti-windup | Match (within Q15) | Discrete Q15 PI with box limit $\pm 24000$ and conditional-integration freeze matches `Decimal` box-PI within 1 LSB. |
| **Inverse Clarke (`vb, vc`)** | **DEFECT OBSERVED** | **`foc_core.c:156-157` scales `v_beta` by $\sqrt{3}/4$ instead of $\sqrt{3}/2$** (`((v_beta * 28378) >> 15) >> 1`, where `28378/32768` is already $\sqrt{3}/2$). Causes exact **0.5x $\beta$-axis voltage amplitude** (`inv_pure_q_0deg`: `dv-dw = 795` vs math `1590`; `inv_pure_d_0deg` with `v_beta=0` matches within 1 tick). |
| SVPWM & Duty | Match (given `va,vb,vc`) | Min-max zero-sequence injection `v - (vmin+vmax)/2` mapped to `[120, 3880]` ticks matches within 1 tick. |
| Angle wrap | Exact | `uint16_t` modulo 65536 wrap (`65530+10->4`, `0+65535->65535`) matches $[0,2\pi)$ and $[-\pi,\pi)$ periodicity. |

### B. Upstream `mjbots/moteus` vs OpenPeripheralCore (`foc_core.c`)
| Topic | Alignment | Convention / Design Difference |
| :--- | :--- | :--- |
| Clarke / Park / InvPark / InvClarke sign & scaling | **Match** (balanced 3-phase, `output.sign=+1`) | `moteus` `ClarkTransform`/`ParkTransform`/`DqTransform` are amplitude-invariant with identical signs when $i_a+i_b+i_c=0$. `moteus` accepts 3 phase currents (rejecting zero-sequence) and applies `output.sign` to `q`. OPC differs on `InvClarke` due to the `v_beta` 0.5x defect above. |
| PI error & integral sign | **Net output match; state sign inverted** | `moteus` `SimplePI` uses `error = meas - desired` and `command = -(p + i)`. Net voltage sign matches OPC (`ref - meas`), but `moteus` `integral` has opposite sign (`-5000` vs `+5000`). |
| Voltage saturation | **Convention diff** | OPC: independent box clamp (`|vd|,|vq| <= 24000`, allowing `|v|=28284` at `20k,20k`). `moteus`: d-axis priority circular limit (`|v| <= max_V` -> `vd=20000, vq=13266.5`). |
| Anti-windup | **Convention diff** | OPC: conditional integration freeze (`int_d` freezes at `10000`). `moteus`: back-calculation (`int_d = -vd - kp*err = -14000`, clamped to `[-max_V, max_V]`). |
| SVPWM bus-voltage scaling | **Normalization diff** | `moteus` `ISR_CalculateBalancedPwm` divides phase voltages by `filt_bus_V`. OPC maps dimensionless Q15 onto `[120, 3880]` ticks; `vbus_raw` is used only for UVLO (`<512`) / OVLO (`>3900`). |
| Angle representation | **Resolution diff** | OPC: `uint16_t` + 8-bit uninterpolated LUT. `moteus`: `float` (`WrapZeroToTwoPi`/`WrapNegPiToPi`) + `RadiansToQ31` + `Cordic` (Q31/float32). |

## 3. Reproduction
```bash
python3 contrib/gemini/G02/foc_oracle.py
```
Compiles `src/core/foc_core.c` + `contrib/gemini/G02/foc_runner.c` into a temporary binary outside the repository (`../.g02_foc_runner_<pid>`) and removes it on exit.

## 4. Unverified Scope
- Hardware target hooks (`mcu_hal_foc_hw_open`, `mcu_hal_foc_hw_apply_pwm`, `mcu_hal_foc_hw_sample_currents`, `mcu_hal_foc_hw_force_safe`), ADC/PWM timing, and dead-time insertion.
- STM32G4 hardware `LL_CORDIC` peripheral path in `moteus` (`#ifdef TARGET_STM32G4`); host `std::sin`/`std::cos` Q31 model was used.
- `moteus` motor-specific features absent from OPC (field weakening, cross-coupling/BEMF feedforward, thermal derating, `kp_q15 > 32767` signed 32-bit overflow in `foc_core.c`).
- Unbalanced 3-phase currents ($i_a + i_b + i_c \neq 0$) on OPC (API only accepts `ia_q15`, `ib_q15`).
