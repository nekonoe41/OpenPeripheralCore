# EV17P63A normal PortExtender with native touch

This is a separate dsPIC33AK512MPS506 image. It does not change either
dsPIC33AK128MC105/106 image and is unrelated to the IIR audio application.

The project owns SPI1 slave transport, GPIO, SCCP1 PWM, clocks, scheduling and
the public touch adapter. Microchip Touch 4.4.0 provides the actual ITC/ADC5
acquisition, calibration, key detection and scroller processing. No alternative
sensing or position algorithm is supplied. The pinned 4.4.0 release is a
reproducible baseline, not a claim to be the latest Microchip release.

## Build and license boundary

Use XC-DSC 4.00 and Microchip.dsPIC33AK-MP_DFP 1.6.273 with
`-mcpu=33AK512MPS506`. The header refuses any other device macro. The complete
source list is `ak_config_bits.c`, `ak_touch_extender.c`,
`ak_touch_extender_hal.c`, `ak_touch_extender_board.c`,
`ak_touch_extender_main.c`, `ak_touch_hardware.c`, `ak_touch_provider.c`, the
portable time/touch/PWM/ADC math modules, and the normal Extender service and
SPI transport. Do not link another target HAL.

Prepare external inputs with `tools/prepare_touch_vendor.py` after accepting
the linked Microchip license. `TOUCH_VENDOR_ROOT` names the extracted package
root. Include `output/files/api/dspic/common`, `features/acq` and
`features/scroller`. Link these official archives from
`output/files/lib/dspic`:

- `acq/qtm_acq_dspic33ak_mp_0x0051.X.a`
- `touch_key/qtm_touch_key_dspic33akmp_0x0002.X.a`
- `scroller/qtm_scroller_dspic33akmp_0x000b.X.a` for stages 2 and 3

Vendor headers, archives, templates and downloaded packs remain external or
under ignored `build/`. The public source contains independently written
adapters and configuration, not Touch vendor assets or firmware binaries.
Generate the exact-target ELF/HEX locally after accepting the external terms.
The project license does not relicense those inputs or authorize distribution
of linked firmware. See [the shared vendor-input notice](../../experimental/normal-port-extender/touch/NOTICE_MICROCHIP_TOUCH_JA.md).

Three build stages use `AK_TOUCH_STAGE=1`, `2` or `3`:

| Stage | Nodes | Independent buttons | Scrollers |
|---|---:|---|---|
| 1 | 2 | logical 0, 1 | none |
| 2 | 5 | logical 0, 1 | QT7 slider, nodes 2–4 |
| 3 | 8 | logical 0, 1 | slider plus QT1 SC wheel, nodes 5–7 |

The exact configurations are under
`experimental/normal-port-extender/touch/ak512-touch-*.json`. Scrollers return
the official filtered absolute position at 8 bits (0–255). Threshold/gain/CSD
values are initial bring-up settings; tuning and electrode response remain
physical validation tasks. Only keys 0 and 1 are advertised as buttons.

## Exact board and peripheral authority

EV17P63A J100 wiring and the official QT7/QT1 electrode connectors are recorded
in those manifests. QT1 must be the **self-capacitance** board; its wheel is
used, not its legacy self-capacitance slider. Use the QT7 three-electrode slider.
The daughterboards are passive sensor connections; tie their grounds to target
ground. Do not join independent host and target power outputs.

SPI mode 0 uses RD6/RP55 SCK, RC6/RP39 MOSI, RC7/RP40 MISO and RA10/RP11 SS.
READY is RD7/RP56, GPIO is RC8/RP41 and PWM is RD2/RP51. This PWM is **SCCP1
OCM1**, not the pad's alternate HRPWM1H function. MPS506 uses SDO1 PPS code 25,
OCM1 code 39, SPI input registers RPINR14/RPINR15 and IEC2 interrupt bits.
These differ from AK128MC105/106 and cannot be silently reused.

CPU stays on reset FRC 8 MHz. Standard peripheral clock is CPU/2 = 4 MHz;
Timer1 uses /8 for a 2 µs monotonic tick, and SCCP1 uses the standard clock.
PLL1 alone supplies a 640 MHz VCO, divided by two into CLKGEN6 at 320 MHz.
ITC, ADC5, CLKGEN6, PLL1, ITC interrupt and the electrode/shield pins are
exclusive touch resources. Ordinary ADC is not exposed. No generated system
initializer is allowed to reset the transport clocks or pins.

Each node uses its CVDAN Y bit. Dedicated shield RB6 is **CVDTX6**, so its X mask
is `X(6)`, not `X(22)`. It connects to QT7 J1-3 through that board's existing
1 kΩ resistor. Shield+ is off, because the selected RA electrodes do not have
CVDTX capability. No unrelated sensing electrodes are driven as shields.

## Execution and failure behavior

Initialization binds time, holds READY low, initializes the external library,
then starts the service with safe outputs and the existing host SESSION
handshake. The real ITC ISR calls `qtm_dspic33a_touch_handler_eoc`. Its completion
callback sets only a volatile flag. All key/scroller processing, snapshot
publication and Extender handling occur in foreground context.

The 20 ms scan schedule and library timer updates share monotonic Timer1.
An in-flight sequence that has not completed in 100 ms is quiesced and returns
`ETIMEOUT`; a cached sample older than 250 ms never returns success. Every
published frame comes from a completed acquisition plus successful official
key/scroller processing. Calibration and faults are reported per electrode.
Unusable scrollers and released contacts return position zero. Flags such as
position-change/reburst alone do not imply contact.

After initialization and on every service call, the adapter verifies the
actual CPU/Timer1/PLL1/CLKGEN6 configuration, ADC5 readiness, ITC enable and
ITC interrupt ownership. A mismatch invalidates touch data. Cancellation
first masks the ITC interrupt, disables and deinitializes the
official provider while clocks remain available, then stops ITC/ADC5 and its
exclusive clock and releases its electrodes/shield as inputs. It never resets
SPI1, Timer1 or SCCP1 during a touch fault.
A provider error invalidates touch data. Recovery requires explicit provider
unbind/reinitialization or target reset; the code never substitutes simulated
measurements or silently downgrades the advertised capability.

The top-level image additionally guards its CPU/Timer1 lease-clock settings
before every transport poll. A stopped or reconfigured lease clock triggers
immediate terminal transport shutdown, READY low and safe GPIO/PWM without
waiting on that broken time source. Touch-only clock/resource faults remain
input errors while the healthy normal transport/output lease continues.
The same guard is checked inside project-owned clock/SPI/PWM deadline loops,
so a timer failure during a register synchronization wait returns an error
instead of preventing the top-level shutdown guard from running.

The official acquisition binary has **unbounded ADC5 ADRDY and ITC DRDY waits
during initialization**. The project's bounded clock setup cannot put a software
deadline around that internal loop. A failed ADC startup can therefore leave
boot waiting with READY low and no output armed. This is an explicit vendor
startup limitation, not a bounded-startup claim. Runtime library call duration
also needs measurement: the 500 µs foreground service budget is a hardware
qualification requirement, not a static timing guarantee.

## Validation boundary

`python3 tools/verify_ak_touch_provider.py --vendor-root "$TOUCH_VENDOR_ROOT"`
runs all three stages against the official API declarations and deterministic
host doubles, with strict warnings and undefined-behavior sanitization. It
checks scheduler/callback sequencing, actual configuration, calibration/fault
conversion, active-bit behavior, release clearing, stale/scan timeout, tick
wrap, reinitialization and vendor errors. It does not execute acquisition or
claim physical sensing.

`python3 tools/verify_ak_touch_registers.py --dfp-root "$DSPIC33AK_MP_DFP_ROOT"`
derives a temporary register fixture from the exact MPS506 header and verifies
SPI/PPS/PWM routing, safe outputs before vendor initialization, boot cleanup,
terminal CPU/Timer1 faults (including failure during PWM synchronization), and
continued lease enforcement after an input-only touch error. The fixture is
generated only under ignored `build/`; it is not distributed as vendor source.

Exact-device build evidence must identify the real compiler, DFP, official
archive hashes and linked symbols. The linked image must have exactly one
ITC ISR and no test double. Hardware validation remains NOT_RUN until actual
EV17P63A/QT7/QT1 tests establish untouched startup, all button states, full
slider travel, wheel wrap, release, fault recovery, cancellation, SPI service
latency, PWM output and output lease behavior while touch runs.

Authority: dsPIC33AK512MPS512 family datasheet DS70005591D tables 11-21,
25-1/25-2 and 26-2; exact MPS506 DFP; official Touch 4.4.0 APIs and library;
official EV17P63A, QT7 and QT1 schematics. Source URLs are in the manifests.
