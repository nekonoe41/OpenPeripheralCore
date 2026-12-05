# MCU HAL design-conformance audit

Baseline: `nekonoe41/Test` main `f6d8c51d261801ef5e1f8a13928c6fee66880b3c`.
Q35 R4 observation: `2fea881dc68d961b57017af7d612796201d69a92`.

## Design retained

The native headers are the sole portable contract. Vendor configuration stays
in exact targets; compatibility code translates semantics instead of becoming
a hardware stack. Hardware compositions are target-private and separately owned.
Unsupported behavior fails closed; static success is never physical HIL.
No new public API, generic scheduler, generic resource framework or ISR was added.

## Reproduced defects and fixes

| Finding | Why it contradicts the design | Correction / regression |
| --- | --- | --- |
| SPI deadlines checked only while waiting | Always-ready hardware bypassed the whole-operation limit in Q35, CK, AK and shared PIC32CM | Per-byte/end deadline checks, error checks with ready flags, safe CS cleanup; 16-byte/4-tick negative test in all four backends |
| HAL_GetTick exposed native ticks | A 100 us source made source-compatible client timing run ten times fast | Millisecond accumulation with fractional carry and modular wrap tests |
| Busy `_IT` requests could be reconfigured/deinitialized or serviced from IRQ stubs | Queue ownership and foreground-only semantics were not enforced | Busy rejection, ADC cancellation, no blocking IRQ service, reentry guard and callback regressions |
| Unsupported settings were silently ignored | ADC width/mode/timing, SPI enum and watchdog requests appeared successful without promised semantics | Reject unsupported fields before hardware mutation; explicit native-policy adoption only |
| GPIO init/toggle used the wrong state | Write-before-init lost its output level; externally forced input altered toggle semantics | Binding-owned output latch, initial-level and input/latch disagreement tests |
| Build reports automatically marked unrun tests passed | A compile-only invocation manufactured broader readiness evidence | Same-process, same-source smoke proof; compile-only classification otherwise; failed-build invalidation |
| Manifest and validator authority gaps | Editing a HIL label or index could pass; Python optimization removed mandatory assertions | Reject unsupported HIL promotion/index drift, explicit runtime checks under normal/-O/-OO; migration artifact/source hashes checked |
| Quantizer arithmetic could wrap | Oversized center-aligned frequency/divisor combinations could become an apparently valid plan | Overflow guard and quotient/remainder rounding; oversized-denominator regression |
| Q35 ADC accepted arbitrary mux codes and inherited pin modes | Supported channels and analog input configuration were not explicit | Exact external-channel whitelist, reserved-pin rejection, explicit acquisition/profile setup and no-write invalid-channel tests |
| Native and endpoint pin maps were conflated | One chip/board does not imply shared SPI role, PPS or ownership | Explicit mailbox firmware binding; separate boot-image contract; no endpoint capability promotion |
| Vendor CI watched old feature branches only | A green ordinary PR/main did not necessarily include exact target compiler gates | Exact XC8/XC-DSC/XC32 and actual-migration workflows now also run on relevant PRs and main |

## Important limits, not covered up

The Q35 R4 core is NOT a deployed CPU-less Port Extender. A register existing in
the DFP is not proof that a proposed event is routable, that FIFOs rearm after
malformed frames, or that DMA publication is a coherent snapshot. The core relies
on externally supplied byte/block/fault/ready pulses. Those hardware bridges,
clock-domain timing, generated CLB image and physical HIL remain open.

The actual R4 codec uses a four-byte cyclic record sent twice; it does not use
the managed sequence/CRC response or the subsequently described reserved/version
response. Two equal copies do not prove freshness or indivisible ADC publication:
both can repeat a stable intermediate record. The current core's ADC_VALID is not
cleared per conversion, and ACK toggles count accepted commands, not all ADC
triggers. No sample-generation equivalence or complete ADC-response coherency
proof may be inferred. Do not promote R4 or change its user-owned synthesis
branch as a side effect of this generic HAL repair.

The generic LUT/FF screen is a mapping estimate, not an official CLB fit and not
a mathematical impossibility proof for every alternative mapping. Preserve the
current experimental work but require exact synthesis/routing and raw-bus tests.

CK/MC PWM implementations exist, but the current register mocks do not exercise
their PWM peripherals. This is now explicit in build scope and PWM documentation;
no new PWM qualification or physical-frequency/stop-state claim is made here.
Q35 native ADC acquisition/electrical qualification likewise remains distinct
from raw-register mock behavior. CPU-less initialization still contains software;
CRC is not authentication, and hardware logic still needs its own fault analysis.

## Acceptance boundary

A local smoke run checks portable behavior, compatibility and four register-mock
backends; the authority tests intentionally inject bad states and run optimized
Python. The required migration/harness commands remain applicable. Exact device
compiler jobs must pass for the proposed revision. Physical HIL remains NOT_RUN;
family-surrogate boards remain EXACT_HIL_BLOCKED. This audit is not a functional
safety certification or a complete absence-of-defects proof.
