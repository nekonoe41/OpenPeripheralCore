# Contributing to OpenPeripheralCore

Bug reports, feature proposals, requests for additional MCUs, documentation
improvements, and pull requests are welcome. **Every pull request requires
maintainer review before merging.** Please read the
[implementation rules](AGENTS.md), [repository map](docs/REPOSITORY_MAP.md),
and [support matrix](SUPPORT_MATRIX.md).

## Report a problem or propose support

Use [Issues](https://github.com/nekonoe41/OpenPeripheralCore/issues). Include
the exact device, board/revision if applicable, operating system, source
version, compiler/DFP versions, reproduction command, expected behavior, actual
result, and a minimal shareable example. Identify whether the result came from
a host test, register mock, vendor build, or physical measurement.

For a new MCU, describe the needed peripherals and provide public authority
for its device header, linker/startup configuration, package pins, and clocks.
A neighboring device does not establish exact-target support.
Use the [security policy](SECURITY.md) for sensitive findings.

## Make a focused change

Keep `include/mcu_hal/` authoritative for portable semantics, shared algorithms
in `src/core/`, and registers/pins/clocks under the exact `targets/` directory.
Compatibility adapters call the native contract. Unsupported behavior must
remain explicit.

Preserve whole-operation deadlines, SPI chip-select ownership, I2C repeated
START and distinct error states, ADC reference facts, and safe PWM/watchdog
behavior. Changes to interrupt/DMA behavior or multi-pin GPIO semantics need
an explicit contract explanation.

Add or update a regression when it demonstrates the bug or changed behavior.
Documentation-only changes need link and factual checks, rather than tests
that merely duplicate the text.

## Verify and describe the result

Run applicable commands from the repository root; the full guide is
[verification](docs/verification.md). Start with:

```sh
python3 tools/mcu.py smoke
python3 tools/migration_accelerator.py self-test
python3 -m unittest discover -s tests/migration_accelerator -v
```

Run the affected experiment's focused suite and exact-device compiler gate
when available. Record actual commands, exit codes, source identity, and
tool versions. Keep `PASS`, `FAIL`, `NOT_RUN`, and `BLOCKED` distinct.
An unrelated passing build or skipped job cannot close a missing gate.

The PR description should explain the problem, the smallest change that fixes
it, the resulting behavior, tests performed, and remaining limitations.
Retain useful failure logs. Host/mock/compiler success must not be described as
hardware qualification.

## Source, licensing, and CI

Submit only material you are authorized to contribute under Apache-2.0.
Keep relevant upstream attribution and modification notices; see
[third-party provenance](docs/THIRD_PARTY.md).

Keep credentials, confidential source, personal data, downloaded SDKs/compiler
archives, generated firmware, toolchains, and local reports out of the source
snapshot. Generated outputs belong under ignored `build/` paths.

Public CI uses hosted runners, read-only repository permissions, and reviewed
commands. It must not execute an untrusted PR checkout in a privileged workflow.
Hardware access and external communication require separate authorization.

## How contributions reach a release

Public contributions are reviewed here. The maintainer incorporates accepted
changes into the maintained development source and publishes an approved
snapshot. Snapshot updates are manual; there is no automatic source
synchronization. Follow [publication](docs/PUBLICATION.md), keep
[CHANGELOG](CHANGELOG.md) current, and preserve the current preview's explicit
limitations.
