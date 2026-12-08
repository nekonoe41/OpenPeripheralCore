# CK256MP508 native touch evaluation image

This separate image links the real Microchip Melody Touch 4.4.0 acquisition,
key and scroller archives. The original adapter supplies board configuration,
scheduling, status conversion and the Extender transport. It contains no touch
acquisition, baseline-tracking or position-estimation algorithm.

The exact target is dsPIC33CK256MP508 on DM330030 Rev2.0. Use the official
ATQT7-XPRO electrodes for two buttons and its three-electrode slider. The final
stage adds the three-electrode wheel of the ATQT1-XPRO **self-capacitance PCB**.
The QT1 self-cap slider is not the selected slider. Stages are separate images:

| Build target | Buttons | Slider | Wheel | Logical node IDs |
| --- | ---: | ---: | ---: | --- |
| ck-touch-buttons | 2 | 0 | 0 | 0–1 |
| ck-touch-slider | 2 | 1 | 0 | 0–4 |
| ck-touch-wheel | 2 | 1 | 1 | 0–7 |

Slider nodes are 2–4 and wheel nodes 5–7. Positions are 8-bit, 0–255; the response
also carries validity and contact state. A changed-position or reburst status
bit alone is not contact. Released/invalid position is zero and must be read
along with the detected flag. Diagnostic signal/reference units are vendor
counts, not a capacitance measurement.

## Wiring and resource ownership

Exact jumper proposals are in
`experimental/normal-port-extender/touch/ck-native-touch-*.json` and the shared
touch evaluation guide. Keep both mikroBUS sockets empty, connect ground, use
3.3V logic, and leave electrode-board VCC/ID/LED wiring disconnected for the
initial electrode-only configuration. This is a short-wire bench setup.

| Logical role | MCU pin / ADC channel | DM330030 header |
| --- | --- | --- |
| Button 1 | RC0 / AN12 | J1-5 |
| Button 2 | RC6 / AN17 | J1-12 |
| Slider 0 | RC3 / AN15 | J1-17 |
| Slider 1 | RD10 / AN18 | J1-19 |
| Slider 2 | RD11 / AN19 | J1-28 |
| Wheel 0 | RB1 / AN6 | J1-22 |
| Wheel 1 | RB9 / AN11 | J1-24 |
| Wheel 2 | RA3 / AN3 | J1-20 |
| Dedicated shield | RB7 / AN2 | J1-13 |
| Partner | RB8 / AN10 | J1-15, **leave unconnected** |

Native touch exclusively owns shared ADC configuration, PTG, DMA1–3, SCCP3–4,
PTG0 interrupt, selected analog pins and their shield PPS routing. All op amps
and DACs are disabled. Ordinary ADC capability is excluded. The original SPI1,
READY, RD5 GPIO and RB14 PWM evaluation mapping remains in this image.

`CK_NATIVE_TOUCH` selects FRC8→PLL(VCO512, post4×2)→FPLLO64→FOSC32 MHz and
FCY16 MHz. MCCP9 uses FP/16 for the existing 1MHz monotonic tick. PWM uses the
corresponding 16MHz clock. The normal/master images retain their own clock
profiles. Clock startup is polled before transport initialization; a missing
lock leaves READY low and the firmware unarmed. It is not a fabricated timed
startup-success guarantee.

Scans are requested every 20ms from foreground monotonic time. PTG0 ISR calls
the official completion handler only. Foreground service performs library
postprocessing and publishes a coherent frame after completion. Actual elapsed
milliseconds update the vendor key timer; rebursts yield to the transport
between scans. Acquisition or a service gap reaching the specified bounds
invalidates data and quiesces the owned acquisition resources. Calibration and
per-electrode faults invalidate the affected scroller.

## Build and verification

Read and accept the package's terms for local Microchip-device use before
materializing it. These commands neither flash hardware nor establish rights
to redistribute vendor source/libraries or firmware:

```sh
python3 tools/prepare_touch_vendor.py --download --accept-microchip-license
export TOUCH_VENDOR_ROOT="$PWD/build/vendor/touch-4.4.0/package"
# Set XCDSC_ROOT and DSPIC33CK_MP_DFP_ROOT to the actual toolchain and pack.
python3 tools/build_normal_port_extender.py ck-touch-buttons
python3 tools/build_normal_port_extender.py ck-touch-slider
python3 tools/build_normal_port_extender.py ck-touch-wheel
python3 tools/verify_ck_touch.py
```

The exact compile gate uses XC-DSC4.00 and dsPIC33CK-MP_DFP1.16.521. Build output,
external headers/libraries and generated board configuration remain under
ignored `build/`. The source package contains only original adapter/config/test
code. The provider archive SHA256 is
`c3346ca3d101f691dc06a5b922013750b482c239d7e530f3d7a76809e3f38763`.

Host ABI-double tests verify state conversion, stale/error clearing, acquisition
timeout and completion arriving during start. They do not execute the sensing
algorithms. Exact firmware links use the real vendor archives and produce a
link map identifying them. Neither test category is physical touch evidence.

## Open hardware gates

Bring up buttons, then slider, then wheel. CSD64, oversampling64, gain1 and
threshold20 are initial tuning values. Confirm clock/tick frequency, untouched
calibration, every electrode, full slider travel, wheel wrap and release.
Measure shield edge timing, worst-case postprocess duration and SPI/lease
behavior; the 500µs foreground budget is an unmeasured bench assumption.
Observe scan errors, sensor faults, loss of host traffic and recovery by reset.
Noise, wet operation, electrode sensitivity and physical position resolution
remain unqualified until measurements exist.

The pinned vendor acquisition initialization has a shared-ADC-ready busy wait
without a deadline. It occurs before the SPI transport can become ready or the
outputs can be armed; a hardware-ready failure therefore leaves boot pending.
Runtime cancellation avoids the vendor PTG busy-wait path and explicitly stops
owned PTG/DMA/SCCP/ADC resources. Runtime starts reject unexpected PTGBUSY before
calling the vendor start function. A stopped or misconfigured Extender clock or
MCCP9 timebase forces GPIO low, PWM high impedance, READY low and SPI off until
reset. These checks do not claim protection against an arbitrary silicon stall.

The debugger array `ck_touch_observed_pin_map` records vendor mapping bytes after
initialization for the electrodes, shield and partner. Its port encoding is not
guessed to manufacture a startup proof; compare it with the physical board
during bring-up.

## Sources and vendor terms

- [Touch4.4.0 package](https://www.npmjs.com/package/%40mchp-mcc/touch-library/v/4.4.0)
- [Root license, matching the pinned package](https://unpkg.com/@mchp-mcc/touch-library@4.4.0/LICENSE.txt)
- [Microchip touch release history](https://onlinedocs.microchip.com/oxy/GUID-8693BF0B-66F3-4EE5-9038-DCF825A87FFF-en-US-19/GUID-E4AEFDC2-9FC5-4E69-BC1C-6BF5495163F4.html)
- [Scroller status and reburst API](https://developerhelp.microchip.com/xwiki/bin/view/applications/touch/libraries/ptc/modular-api-reference/scroller-module/)
- [CK shared-ADC pin restriction](https://onlinedocs.microchip.com/oxy/GUID-1B9D4635-2151-4E5D-9BFB-EE9E513397AC-en-US-5/GUID-7B9D3030-2B0B-43EB-8BF4-68468BA0E9E9.html)
- [Exact CK256MP508 datasheet](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/DataSheets/dsPIC33CK256MP508-Family-Data-Sheet-DS70005349J.pdf)

The separately acquired vendor package retains its own terms and notices.
The public source includes only project-owned adapters and configuration; it does
not include raw vendor assets or native Touch firmware. The Apache-2.0 project
license does not relicense the external package or authorize distribution of
linked firmware. See [the shared vendor-input notice](../../experimental/normal-port-extender/touch/NOTICE_MICROCHIP_TOUCH_JA.md).
Version 4.4.0 is the pinned API compatibility baseline; no latest-version claim
is made. Physical HIL and vendor execution on this public snapshot need separate
recorded evidence.
