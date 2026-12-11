# Roadmap

OpenPeripheralCore starts with a v0.1.0 Development Preview. This roadmap records
engineering priorities, not delivery dates or claims that unfinished work is
complete. Current evidence is in [SUPPORT_MATRIX](SUPPORT_MATRIX.md).

## Initial source preview

Publish the reviewed six-target HAL, source-migration adapters, technical
assessment tools, experimental Port Extenders, and reproducible host checks.
Keep source provenance, license notices, English canonical documentation,
Japanese entry guides, and explicit hardware limitations together.

The preview is accepted by its documented scope. A working source assessment,
passing host test, or exact compiler result cannot substitute for a different
gate.

## CPU-less hardware closure

Continue the Q35 R3 research with the failed generic resource screen visible.
The next design changes need measured resource reduction or a justified hardware
partition, followed by official exact-device fit/routing and generated-image
provenance. Integrate matched peripheral bridges and re-run adversarial tests
before considering a deployable image.

Then collect exact-board measurements for framing recovery, timeout behavior,
PWM updates, ADC capture, and physical output behavior. The design's zero-runtime
CPU requirement must remain explicit; boot initialization is a separate phase.

## Board qualification

Complete pin/clock/voltage authority and measured HIL for the exact eligible
Q35, CK, and MC boards. For AK, JH, and GC, obtain exact-device hardware or keep
the surrogate-board block. Record firmware hashes, wiring, instrumentation,
reproduction steps, and measured timing with each result.

## Migration and platform development

Improve technical assessment coverage using reproducible cases and reviewed
rules. Preserve fail-closed behavior for missing evidence and unsupported
semantics. Broaden supported APIs or targets only with corresponding contracts,
exact compiler validation, and clear hardware status.

Exercise Windows and Linux host paths, vendor bootstrap reproducibility, and
source-ZIP operation. Additional MCU support requests are welcome through
[Issues](https://github.com/nekonoe41/OpenPeripheralCore/issues).

## Experimental dsPIC audio

Evaluate a portable IIR processing example for dsPIC33AK behind a standalone
audio adapter, without changing the peripheral HAL contract. Qualify numerical
behavior and reproducible builds first, then measure DMA/clock recovery and
worst-case processing time on the exact board before making real-time or
hardware-support claims. Publish only a reviewed, license-cleared snapshot.

## Release discipline

Use manually reviewed snapshots, Semantic Versioning, changelog entries, and
GitHub Releases. External contributions receive review before merging.
Promoting experimental behavior or claiming stable hardware support requires
evidence for the advertised behavior. No unattended synchronization or automatic
promotion of test results is planned.
