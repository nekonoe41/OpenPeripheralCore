# G06: STM32 HAL / CMSIS-Driver Independent Specification Oracle

Independent specification oracle for OpenPeripheralCore compatibility layers (`compat/stm32-hal/` and `compat/cmsis-driver/`), built without modifying any core repository files.

- **Base SHA**: `6b85fc881be6e0ef342c7c45079e2e3eb599ad07`
- **License**: Apache-2.0 (matching repository `LICENSE`, `NOTICE`, `compat/stm32-hal/NOTICE.md`, `compat/cmsis-driver/NOTICE.md`)
- **Scope**: SPI / I2C / GPIO fail-closed behavior, conflicting error precedence, mock-vs-implementation isolation, and reproducible minimal failing vectors.

## Referenced Contracts & Specifications

- `AGENTS.md`
- `docs/contracts/HAL_CONTRACT.md` (HAL Contract v0.4)
- `docs/migration/STM32_HAL_PROFILE.md`
- `docs/migration/CMSIS_DRIVER_PROFILE.md`
- `include/mcu_hal/{status,spi,i2c,gpio,time}.h`
- Upstream CMSIS-Driver API surface pinned at `ARM-software/CMSIS_6@a35b6f64798d97779c69eac3f6d2a37c17455a12` (SPI v2.3, I2C v2.4, GPIO v1.0, Apache-2.0)

## Files

| File | Role |
|---|---|
| `oracle_native.h`, `oracle_native.c` | Independent strict native HAL oracle backend enforcing open/close state, SPI fault auto-close, 7-bit I2C address range, non-zero frequency, and GPIO error injection |
| `test_stm32_oracle.c` | STM32 HAL SPI/I2C/GPIO fail-closed and error-precedence verification suite |
| `test_cmsis_oracle.c` | CMSIS-Driver SPI/I2C/GPIO fail-closed and error-precedence verification suite |
| `test_mock_vs_impl.c` | Differential test linking `tests/compat/mock_native.c` to isolate mock-derived limits/masking from compat-layer implementation |
| `test_minimal_failing_vectors.c` | Reproducible minimal failing vectors (`FV-STM32-01..07`, `FV-CMSIS-01..05`) originally demonstrating 12 discrepancies on the pinned baseline; now regression checks for the compatibility fix |
| `Makefile` | Builds binaries under `build/g06-oracle/` (gitignored) with `-std=c11 -Wall -Wextra -Werror -pedantic` |

## Reproduction

```bash
make -C contrib/gemini/G06 build
make -C contrib/gemini/G06 run-passing
make -C contrib/gemini/G06 run-failing-vectors
```

`run-passing` exits `0` when all verified fail-closed, precedence, and mock-vs-impl checks pass.
The vector executable exits `1` on the pinned baseline, reproducing 12 discrepancies; on the fixed revision all 12 must pass. Run the suites together with `make -C contrib/gemini/G06 run`. The mock-vs-implementation checks directly exercise the intentionally permissive native fixture as well as the fixed adapter: a mock accepting an invalid operation is not evidence that a compatibility entry point accepts it.
