# Experimental projects

[Home](../README.md) · [Repository map](../docs/REPOSITORY_MAP.md) · [Support matrix](../SUPPORT_MATRIX.md)

These projects are experimental. Physical hardware verification is
`HIL_NOT_RUN`; software checks and vendor builds apply only to their named scope.

## Q35 runtime CPU-less research

Start with the [English overview](q35-cpu-less/README.md) or
[日本語](q35-cpu-less/README.ja.md). R3 includes a behavioral model, selected
reference RTL, host/RTL tests, and exact-device integration-boundary code.

The design goal is no CPU execution after boot initialization. The generic
resource screen fails: the engine uses 229 four-input LUTs / 111 FFs, and the
full top uses 237 LUTs / 164 FFs against the engine screen's 128-element reference
budget. Verified official CLB fit/routing and a deployable image are absent.
The [architecture document](../docs/q35-true-cpu-less-r3.md) defines the protocol
and the remaining hardware partition.

## Normal Port Extender

The [shared service and 48-byte protocol](normal-port-extender/README.md)
provide GPIO/PWM/ADC evaluation with MC, CK, and AK bindings. Use the
[Japanese starting guide](normal-port-extender/START_HERE_JA.md) and
[evaluation procedure](normal-port-extender/EVALUATION_JA.md) for the selected
exact board/image.

The [MC106 evaluation board](../docs/evaluation/AK_EV74H48A_EV02G02A_JA.md)
is a separate experimental binding. MC105 and MC106 images are not
interchangeable, and an MC106 result cannot qualify the native MC105 target.

## Other Q35 implementations

| Implementation | Purpose | Boundary |
| --- | --- | --- |
| [Managed Port Extender](../docs/q35-managed-port-extender.md) | CPU-managed validation, lease, and output control | Separate image/protocol; HIL_NOT_RUN |
| [Hardware-only SPI/DMA mailbox](../docs/q35-hardware-mailbox.md) | Minimal hardware data path | Limited framing/acceptance guarantees; HIL_NOT_RUN |
| [R3 reference RTL](q35-cpu-less/README.md) | Hardware protocol-authority research | Resource FAIL; generated exact-device image BLOCKED |

Exact-device code stays under [targets/](../targets/). Generated firmware and
evaluation packages belong in ignored `build/` paths. Preserve each guide's
resource ownership, session, and physical-measurement requirements.
