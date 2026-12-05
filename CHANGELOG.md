# Changelog

Project versions follow Semantic Versioning. During the 0.x Development Preview,
interfaces may change between minor releases; changes and migration notes are
recorded here. Published releases are created only from an approved snapshot.

## [0.1.0] - 2026-12-05

### Added

- First OpenPeripheralCore source snapshot, with no inherited Git history.
- Native GPIO, SPI, I2C, ADC, PWM, watchdog, and monotonic-time contracts with six
  exact-device Microchip backends.
- Thin STM32 HAL and CMSIS-Driver source-migration profiles.
- Offline technical migration assessment, reports, and checked-in migration
  examples.
- Experimental GPIO/PWM/ADC Port Extenders and Q35 R3 runtime CPU-less model,
  reference RTL, tests, and explicit deployment checks.
- English canonical documentation and Japanese entry guides.
- Apache-2.0 license, retained upstream attribution, contribution policy,
  security policy, support matrix, and manual snapshot publication process.

### Corrected during candidate preparation

- Restricted the CPU-less DFP scan to exact PIC18F56Q35 files, with tests that
  reject capability borrowed from another device in the same pack.
- Preserved upstream Arm copyright and modification notices in compact
  CMSIS-Driver declarations.

### Initial public CI and presentation

- Select the PIC32CM normal extender board provider explicitly rather than using
  a weak linker definition, to support Windows/MinGW without changing the
  fail-closed default or evaluation board behavior.
- Link the full GPIO compatibility regression against explicit native mocks
  instead of relying on ELF linker garbage collection.
- Preserve LF checkout and generated report bytes across Linux and Windows
  without normalizing user-input fingerprints or relaxing byte comparisons.
- Show the project banner and live CI links in both entry-point READMEs.
- Gate the first prerelease on the same commit passing host and vendor CI.

### Known limitations

- All physical hardware validation remains `HIL_NOT_RUN`.
- Related AK, JH, and GC evaluation boards cannot close exact-device HIL.
- Q35 R3 generic synthesis fails the resource screen; verified exact-device CLB
  fit/routing and a deployable generated image are absent.
- Migration assessments and vendor builds do not establish timing, electrical,
  DMA/IRQ equivalence, or production suitability.

See [SUPPORT_MATRIX](SUPPORT_MATRIX.md) for the current candidate's recorded
results and [ROADMAP](ROADMAP.md) for follow-up work.
