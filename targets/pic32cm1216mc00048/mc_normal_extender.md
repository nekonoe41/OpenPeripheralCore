# PIC32CM1216MC00048 normal Port Extender image

This is a separate, experimental **polling SPI-client/slave image**. The
existing `mc_hal.c`, `mc_platform.c` master boot and smoke image are unchanged.
No flash, IRQ-driven SPI, DMA, throughput rating, or physical HIL is implied.

## Concrete EV15N46A evaluation image

The separate `mc-eval` build now links `mc_normal_extender_ev15n46a.c` with
`MC_NORMAL_EXTENDER_EV15N46A`. See the [Japanese board guide](mc_normal_extender_ev15n46a_ja.md)
and [source authority record](mc_normal_extender_ev15n46a_authority.json).
Its SERCOM1 link is PA16 MISO, PA17 CS, PA18 MOSI, PA19 SCK, all mux C,
DOPO3/DIPO2; EXT1/J200 pins17/15/16/18 respectively. READY is PA21/J200 pin6.
Logical GPIO moves to PA20/J200 pin5 through the separate
`mc_normal_extender_platform.c` composition of the unchanged native platform
leaf. It replaces `mc_platform.c` only in this image; master target files are
unchanged. PWM remains PA08/EXT2 pin3, ADC PA02/J700 pin1.

The board runs at 3.3 V (J102 pins2-3), with J101 fitted, no expansion/PDEC
devices, and EDBG DGI disabled. The external SPI host must provide mode0
full-duplex transfers, independent CS control and READY input at compatible
logic levels. The integrator maps these signals to their host hardware/API.
Initial host settings are
1 kHz mode0, 48-byte frames, 2 ms CS setup/high gaps, READY pacing; these are
bring-up settings, not a measured speed guarantee. The lease is 5 s.

Evaluation boot explicitly uses `pe_init_host_session`: outputs become safe
before any session can be adopted. A low CS during boot leaves READY low and
the initialized transport waits until CS returns high, rather than requiring
a reset. The host must reserve/persist a fresh nonzero session before SESSION;
this is not a durable MCU epoch or protection against malicious full-handshake
replay. The original `mc` build below retains its unresolved/durable-provider
contract and SERCOM0 mapping.

## Exact implementation and default state

`mc_normal_extender_spi.c` implements actual SERCOM0 client register operations
using `PIC32CM-MC_DFP 1.5.244` symbols for **PIC32CM1216MC00048**. It configures
MODE=SPI_SLAVE, 8-bit mode 0/MSB-first, immediate RX overflow notification,
RXEN, PLOADEN and SS-low detection. Its callbacks are wired directly into the
shared `pe_spi_hw_t` transport. Reset/enable/preload waits use native monotonic
deadlines. Reset clears RX/TX buffers, W1C clears error/SS/TXC state, and stop
explicitly disconnects MISO PMUX even if peripheral synchronization fails.

The default `mc_normal_extender_board()` returns a zero/unreviewed board
descriptor. Main records `MCU_HAL_ESTATE` in a debugger-visible boot-status variable and
stays in an inert loop **before accessing peripheral registers**. Thus the default image
can compile/link the real implementation without inventing product wiring,
voltage, safe policy or a reusable boot token. It is not a ready-to-flash board
image. To use a custom reviewed provider, define
`MC_NORMAL_EXTENDER_EXTERNAL_BOARD` for the whole image and link exactly one
source implementing `mc_normal_extender_board()`. Do not combine it with
`MC_NORMAL_EXTENDER_EV15N46A`. The explicit selection avoids linker-dependent
weak symbols and fails at link time if a requested provider is absent. Provision:

- Four exact SERCOM0 PAD routes, DOPO/DIPO, and a separate active-high READY pin
- Enabled capabilities, safe output policy, operation timeout strictly shorter
  than the lease, and lease duration
- Measured/configured ADC VDDANA voltage and PWM frequency/polarity/stop state
- A persistent fresh, nonzero session provider that prevents epoch reuse in the
  replay horizon, including power-loss recovery; no constant fallback exists

`reviewed=true` is the integrator's assertion, not automated board validation.
The descriptor and host timing still require physical review.

## Pin and native composition authority

DFP-proven package alternatives are PA04/05/06/07 mux D and PA08/09/10/11 mux C
for PAD0/1/2/3 respectively. Mixed alternatives are accepted only per PAD.
DOPO determines `{MISO,SCK,SS}` as `{0,1,2}`, `{2,3,1}`, `{3,1,2}` or `{0,3,1}`;
DIPO must name the remaining PAD. These are package facts, **not evaluation-board
connector claims**. The host fixture's PA04 MISO, PA05 SCK, PA06 SS and PA07 MOSI
is only a register-test fixture, not an enabled firmware profile.

MISO's fallback PORT direction is intentionally input. DS60001638E 27.6.1,
Figure 27-3 selects the peripheral's **Data+Config** bundle instead of PORT
control when PMUXEN is set; section 27.6.2.2 requires selecting/enabling the
peripheral function. SERCOM then owns MISO output enable and tri-states it with
SS high (31.6.2.6.2). The test verifies that only READY gets a GPIO DIRSET, and
MISO is disconnected/input on stop. This is source authority, not an electrical
tri-state measurement.

READY may be explicitly selected from PA18, PA20 or PA21. Its low latch is set
before output direction; it is lowered before processing/recovery and raised
only after reply preload. Pin selection must be reconciled with actual board
loads. No board pin is silently selected. These candidates avoid all implemented
SPI, GPIO, PWM and ADC resources. PA08 SPI is rejected when PWM is enabled.

The unresolved build's fixed native resources are PA19 status GPIO, PA08 TCC0/WO0
PWM, and PA02 ADC0/AIN0, all instance/channel zero. The new HAL composition reuses
`pic32cm_sercom_hal.inc`, `pic32cm_tcc_pwm.inc`,
`pic32cm_standard_adc.inc`, and the GPIO/PWM leaf functions in `mc_platform.c`.
It binds platform readiness to the separate slave initializer. It **never calls
`mc_hal_platform_initialize()`**, so it does not establish the master SPI
outputs or drive PA15 software CS. Link this composition instead of `mc_hal.c`.
The included synchronous SPI/I2C master APIs must not be used concurrently;
SERCOM0, its pins and the native output resources have one image owner.

ADC is 12-bit/full-scale 4095. The existing native HAL calls its INTVCC2
selection `MCU_HAL_ADC_REF_INTERNAL`; electrically the reference is **VDDANA**, not
an independent bandgap. The board must supply its actual 2.7–5.5 V VDDANA value.
Board configuration, calibration accuracy and physical measurements remain open.

## Time, pacing and fault boundary

The initializer checks the actual reset clock tree: OSC48M/12, GCLK0 direct,
CPU/1, giving nominal 4 MHz. Unknown clock trees, an already bound time source,
already-owned SysTick or masked interrupts are rejected. SysTick runs at 1 ms,
and its ISR only increments a 32-bit monotonic tick. SERCOM/protocol/native HAL
work stays in one polling task. The image owns SysTick; interrupts must remain
enabled and cannot be blocked for a millisecond or more without losing ticks.
This clock has oscillator tolerance and is not a measured precision timebase.

The host must obey READY, SPI mode 0/MSB-first, exactly 48 whole bytes per CS,
reviewed SCK/inter-byte spacing, minimum SS-low-to-first-SCK preload setup, and
CS-high turnaround. READY is not a negotiated SCK limiter. The client has only
one TX DATA slot plus shift register and a two-level RX buffer. The driver waits
for the first preloaded byte to vacate DATA before permitting READY; the shared
transport can then queue a second byte. Each later DATA write also has the
specified device synchronization delay. **No supported SCK rate or gap is claimed
before hardware measurement.**

Overflow, ERROR, an observed TXC while SS has already returned low, or SSL while
SS is high without an observed selection latch a transport fault. These flags
detect missed full CS transactions/high gaps conservatively. They cannot prove
absence of sub-byte CS glitches or every TX underrun; there is no invented
hardware underrun flag. Client-mode TXC denotes SS rising, not host-mode TX
buffer exhaustion. After a fault, an SS-high reset is required before a reply
can be prepared. Physical MISO tri-state, READY ordering and error recovery
remain HIL-open. Output lease enforcement remains cooperative and cannot replace
an independent hardware safety circuit/watchdog.

## Build and test inputs

Use XC32 6.00, `-mprocessor=PIC32CM1216MC00048`, and `-mdfp` pointing to the
**device-specific** `PIC32CM1216MC00048` directory in MC DFP 1.5.244, with normal
repository `include/` and target include paths. Full image sources:

- `mc_normal_extender_main.c`, `mc_normal_extender_board.c`,
  `mc_normal_extender_spi.c`, `mc_normal_extender_hal.c`, `mc_platform.c`
- `experimental/normal-port-extender/port_extender.c`, `pe_spi_transport.c`
- `src/core/time.c`, `adc_math.c`, `pwm_math.c`
- Exact DFP `gcc/system_pic32cm1216mc00048.c`; vendor specs provide startup/linker

Do not link `mc_hal.c` or `mc_smoke_main.c` in this image. The central image build
tool records the actual compiler/DFP result separately; source/header inspection
and host execution do not close that gate.

Focused host test, from repository root:

```sh
cc -std=c99 -Wall -Wextra -Werror -pedantic -DMC_NORMAL_EXTENDER_TEST \
  -Iinclude -Itests/port_extender/mc_mock \
  tests/port_extender/mc_test_spi.c \
  targets/pic32cm1216mc00048/mc_normal_extender_board.c \
  targets/pic32cm1216mc00048/mc_normal_extender_spi.c \
  src/core/time.c -o /tmp/mc-test-spi
/tmp/mc-test-spi
```

The test models only used SFR fields and side effects; it covers descriptor
rejection, native profile composition, reset-clock rejection, SysTick binding,
PMUX direction, slave mode, RX/TX, two-stage preload, READY, missed edges,
overflow/error latches, SS-active refusal, one whole-reset deadline, stuck
reset/enable/preload recovery, and MISO disconnect. The repository verifier
also offers AddressSanitizer/UndefinedBehaviorSanitizer execution. Record results
for the current source; historical runs do not establish this candidate's state.
Host/register results are **host/static evidence**, not vendor-codegen or HIL.
Current exact-image compile/link is determined by its `build-evidence.json`.
Physical HIL and Windows USB transport operation remain **NOT_RUN**.

## Primary sources

- [MC DFP 1.5.244](https://packs.download.microchip.com/Microchip.PIC32CM-MC_DFP.1.5.244.atpack):
  device `component/sercom.h`, `component/{gclk,mclk,oscctrl,port}.h`,
  `pio/pic32cm1216mc00048.h`, startup SysTick vector and system 4 MHz definition
- [PIC32CM MC00 datasheet DS60001638E](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU32/ProductDocuments/DataSheets/PIC32CM-MC00-Family-Data-Sheet-DS60001638.pdf):
  sections 11.7, 31.6.2.6.2, 31.6.3.2, 31.6.3.6, 31.7, and ADC reference selection

Required physical gates: actual connector/load/safe-state checks,
session reset/brownout tests (durable-session implementation for non-eval use),
exact image build evidence,
READY/CS/MISO timing and throughput, short/long/glitched CS, link loss/lease,
GPIO/PWM safe waveforms, ADC reference/accuracy, and reboot replay rejection.
