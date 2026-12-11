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

## Experimental waveform capture and binary verification

Evaluate an embedded engineering capture reference, beginning with a
single-channel triggered analog trace on a dsPIC33AK device and a portable,
host-tested capture contract. A hardware-timestamped digital input is an
optional follow-on, not a multi-channel logic analyzer claim. The first
demonstration should publish reproducible setup, raw captures, trigger and
overrun behavior, and exact-board wiring. Acquisition rate, firmware processing
cost, and host transfer throughput are distinct measurements.

An independent track will investigate Lean 4 equivalence for one bounded
integer post-processing leaf from a linked image, with explicit ISA, ABI and
memory assumptions. Only if a tuned compiler baseline leaves a measurable
bottleneck should an isolated, verified rewrite be considered for hardware.
Unknown instructions, unverified proof or changes beyond the designated bytes
must reject the rewrite. Compare repeatable cycles and end-to-end impact on the
same board. Do not rewrite interrupt handlers, startup, or I/O register access.

This is exploratory work. It adds no supported HAL API, hardware qualification,
performance claim, or runtime patching to the Development Preview. Keep the
workflow reusable across device families only where a second target proves it.

### 90-day experiments, ordered by evidence

1. **Board bring-up:** reproduce one analog trigger-before/after capture on
   the exact off-the-shelf dsPIC33AK kit. Validate buffer ownership at
   DMA stop/rearm and force an overrun; no valid but torn frame may be emitted.
   Start with capture then drain and keep the oscilloscope as a reference.
2. **Prove and measure useful compute:** use min/max only as an initial
   proof check. Compare realistic fixed-point DSP kernels against a tuned
   compiler baseline and choose a measured bottleneck. Require both
   equivalence and meaningful measured improvement; a no-speedup result
   is acceptable and does not delay the capture reference.
3. **Prove portability:** replay the capture contract and proof-artifact
   workflow on one PIC32CM target; model its own ISA/ABI. A single digital
   edge overlay is optional after analog validation; require measured
   alignment and explicit desynchronization detection rather than
   pairing separate streams by slot number.

Proposed adoption signal after qualification: an independent engineer
captures their own event on a Microchip evaluation board and can repeat it
from the published wiring and replay instructions. These are milestones,
not confirmed HIL, performance, device coverage, or release dates.

## Release discipline

Use manually reviewed snapshots, Semantic Versioning, changelog entries, and
GitHub Releases. External contributions receive review before merging.
Promoting experimental behavior or claiming stable hardware support requires
evidence for the advertised behavior. No unattended synchronization or automatic
promotion of test results is planned.
