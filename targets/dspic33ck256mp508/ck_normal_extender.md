# dsPIC33CK256MP508 normal Port Extender integration

This is a **separate experimental SPI1-slave image**, not a mode added to the
existing SPI master HAL. It links the existing native GPIO, PWM and ADC drivers
through a separate platform composition. `ck_platform.c` and `ck_smoke_main.c`
are intentionally absent from this image. Their source and master boot behavior
are unchanged.

The explicitly selected **`ck-eval` / DM330030** image now has a concrete board
provider. Follow [the Japanese DM330030 guide](ck_dm330030_eval_ja.md) for the
reviewed connector mapping, USB power/jumpers, Windows programming and host
requirements. Its host-session handshake and bench timing assumptions do not
promote physical HIL. The generic `ck` image remains unresolved and inert.

## What runs, and what is still unbound

`ck_normal_extender_initialize()` contains executable exact-device PPS, SPI1,
CCP9 timebase, GPIO/PWM/ADC composition and shared transport initialization.
`ck_normal_extender_main.c` polls the transport from the single owner task.
Without `CK_NORMAL_EXTENDER_DM330030`, `ck_normal_extender_board.c` returns NULL. Consequently, the generic
firmware records `MCU_HAL_ESTATE`, keeps reset-state high-impedance pins and
never advertises READY or enables SPI. This is deliberate: no physical board
schematic binding, measured timing policy or durable session store is selected.

To commission a board, replace the board-provider translation unit with a
reviewed `ck_normal_extender_board_t`. Review flags are integration assertions,
not evidence produced by the code. A test fixture setting them does not close
board or HIL gates. The descriptor must supply:

- A schematic/connector, electrical supply/load and reset-safe-state authority
- Five distinct link pins within RP64..RP79 (RD0..RD15): host SCK, host MOSI,
  device MISO, active-low SS, and active-high device READY; the native GPIO RP
  cannot be a link pin (RD3/RP67 generic, RD5/RP69 DM330030). The DM330030 build
  also rejects USB-UART pins RD3/RD4 for link use
- Reviewed polling, maximum SCK, minimum SS-high and SS-to-first-clock times
- A fixed native-resource profile with explicit safe levels and ADC reference
- A `next_session` callback which durably reserves a fresh nonzero epoch across
  resets and power loss; failure or zero fails before hardware is enabled.
  Alternatively, explicit `host_session=true` selects the evaluation handshake
  with `next_session=NULL`; see the shared protocol's replay/security limits

The generic image has **no default link pin assignments, constant boot epoch, flash writes,
IRQ transport, DMA transport, or hardware validation claims**. The RD pin
numbers used by its generic host register fixture are test data only.
The DM330030 fixture additionally runs the actual evaluation provider: RD8 SCK,
RD6 MOSI, RD7 MISO, RD2 SS, RD9 READY; 1 kHz SCK, 2 ms minimum SS phases,
5 s lease. It explicitly sets `evaluation_timing=true`, `timing_reviewed=false`.

## Exact-device authority

Reviewed official sources:

- [dsPIC33CK256MP508 family data sheet DS70005349J](https://www.microchip.com/content/dam/mchp/documents/MCU16/ProductDocuments/DataSheets/dsPIC33CK256MP508-Family-Data-Sheet-DS70005349J.pdf)
- [SPI with Audio Codec Support FRM DS70005136B](https://www.microchip.com/DS70005136), section 3.4.1 explicitly describes SS-high SDO tri-state
- [Microchip dsPIC33CK-MP DFP 1.16.521](https://packs.download.microchip.com/Microchip.dsPIC33CK-MP_DFP.1.16.521.atpack)
  (`xc16/support/dsPIC33C/h/p33CK256MP508.h` and
  `xc16/support/dsPIC33C/gld/p33CK256MP508.gld`)

The image uses these exact register facts:

| Area | Authority and behavior |
| --- | --- |
| Link PPS | Tables 8-4, 8-6, 8-7: RP64..79 map RD0..15; output function 5 is SDO1; RPINR20 selects SCK1 and SDI1, RPINR21 selects SS1; no SCK output mapping is installed |
| SPI1 | Section 17, registers 17-1 onward: MSTEN=0, 8-bit MSB-first, CKP=0/CKE=1 (mode 0), SMP=0, SSEN=1, ENHBUF=1; RX empty/TX full flags drive byte service; overflow, underrun and frame error invalidate the whole transaction |
| Reset/stop | Clearing SPIEN resets the SPI module/FIFOs; restart only occurs with sampled SS high; stop also makes the MISO TRIS bit an input; SS/SCK/MOSI remain inputs throughout |
| Timebase | Section 22.2 and register 22-1: CCP9 CCSEL=0, MOD=0, T32=1, CLKSEL=0 (FP=FOSC/2), TMRPS=1 (divide by 4), period FFFFFFFF; no output pin or interrupt enabled |
| Clock | Existing configuration bits select nominal 8 MHz FRC; initialize verifies COSC=FRC, no pending clock switch, FRCDIV=0 and DOZEN=0 |
| PWM clock composition | Registers 12-1 and 12-12: PCLKCON MCLKSEL=0 selects FOSC, DIVSEL=0 selects divide by 2; after native open, PG1CONL.CLKSEL=2 selects that 4 MHz divided clock, matching CK_FCY_HZ |

The separate PWM clock composition is necessary because existing `ck_pwm.c`
resets PG1CONL during open and leaves CLKSEL at its no-clock reset value. This
image selects the clock after `pe_init()` has opened and safely stopped PWM,
before the SPI endpoint becomes ready. It does not change the existing master
image. Profile validation repeats the native planner and rejects period counts
below 16, the low-resolution minimum in the data sheet. Other PWM waveform
semantics remain native-driver behavior and require the existing waveform/HIL
review; a register-mock pass is not such a review.

## Native-resource binding

Only resources already implemented by this exact target can be enabled:

- GPIO: `CK_GPIO_STATUS`, RD3 generic or RD5 DM330030, push-pull digital output;
  descriptor safe level. `ck_normal_extender_hal.c` compiles the unchanged
  native HAL body with the RD5 mask only in the explicitly selected board image
- PWM: native instance/channel 0/0, PG1H on fixed RB14; descriptor frequency,
  duty, polarity and stop policy; GPIO TRIS starts high impedance
- ADC: native instance/channel 0/0, AN0/RA0, 12-bit full scale 4095,
  VDD reference; descriptor must supply reference in 3.0..3.6 V range. DM330030
  uses nominal 3.3 V, not a measured calibration; it disables internal op amps
  and accepts a jumper from the on-board potentiometer to AN0

The native functions execute from the owner task after a complete, valid SS
frame. They are not called from an ISR. They retain native deadline/status
semantics. The timebase is a real free-running 32-bit peripheral: synchronous
ADC warm-up/conversion and PWM update waits do not stop time. Coherent
upper/lower/upper reads handle 16-bit bus rollover without a software tick ISR.
Enabled ADC/PWM operation timeouts must be positive and shorter than the lease;
invalid timeouts and native PWM enum values are rejected before any register write.
Tick resolution is nominally one microsecond, subject to actual FRC tolerance;
clock calibration/measurement remains a board gate. The unsigned deadline
half-domain observation bound is approximately 35.8 minutes, not a 16-bit
software-extension polling limit. Do not change clock, enter sleep, rebind time
or reuse CCP9 while this image owns its native drivers.

## Host timing and transport limits

The host must observe READY high before selecting the device, meet the reviewed
minimum SS-high and SS setup intervals, and transfer **exactly 48 complete
8-bit words**, mode 0, MSB first. READY is deasserted by the shared transport at
observed selection, before synchronous service/recovery, and during restart;
it is asserted only after a stable previous-response snapshot is preloaded.
The host must wait for the next READY assertion before another frame. READY
is flow control, not an authentication or independent safety signal.

This implementation is task-polled. The initial descriptor ceiling is 10 kHz,
with a required poll interval no greater than half one byte period, and both
SS-phase minimums at least twice that poll interval. These are conservative
software admission constraints, **not measured rates or a real-time guarantee**.
The descriptor timing assertions require target WCET measurements. There is
no implicit assumption that back-to-back wire transactions are supported.
The DM330030 provider narrows that ceiling to 1 kHz for evaluation. If SS is
already low at boot, transport initialization returns EBUSY with READY low and
MISO high-Z; the main loop keeps polling the initialized transport and resumes
preparation after SS rises. A 10 kOhm external SS pull-up is required by the guide.
An entirely missed CS pulse is rejected rather than reconstructed from FIFO
bytes. Overflow, underflow and whole-byte short/long transactions are rejected.
A partial trailing byte after 48 complete words may not be distinguishable
using these SPI status flags; arbitrary bit-count framing is unsupported and
must be covered by host conformance/electrical validation.

There are no spin-count timeouts. SPI reset/configuration uses direct CK SFR
writes, which have no synchronization busy handshake. The only retry loop is
the coherent 32-bit timer read, not a peripheral completion timeout. Native
operations are bounded by the supplied native deadlines. Leases are cooperative
and include scheduling plus native recovery latency; they do not replace a
physical interlock or independently reviewed watchdog.

## Build inputs

Use XC-DSC 4.00, `-mcpu=33CK256MP508`, DFP 1.16.521, and the exact-device
`p33CK256MP508.gld`. Include directories:

- `include`
- `targets/dspic33ck256mp508`
- `experimental/normal-port-extender`

Sources:

- `targets/dspic33ck256mp508/ck_config_bits.c`
- `targets/dspic33ck256mp508/ck_hal.c`
- `targets/dspic33ck256mp508/ck_pwm.c`
- `targets/dspic33ck256mp508/ck_normal_extender.c`
- `targets/dspic33ck256mp508/ck_normal_extender_board.c`
- `targets/dspic33ck256mp508/ck_normal_extender_main.c`
- `experimental/normal-port-extender/port_extender.c`
- `experimental/normal-port-extender/pe_spi_transport.c`
- `src/core/time.c`, `src/core/adc_math.c`, `src/core/pwm_math.c`

The unresolved `ck` build needs no defines. The separate `ck-eval` build sets
`CK_NORMAL_EXTENDER_DM330030` and replaces `ck_hal.c` with
`ck_normal_extender_hal.c`; never compile both native HAL sources into one image.
The target build runner owns
compiler/DFP discovery and build-evidence generation. The default image being
inert does not excuse compiling only a stub: all the above driver sources must
compile and link against the exact DFP.

## Evidence and remaining gates

`tests/port_extender/ck_test_normal_extender.c` compiles the actual CK adapter,
shared protocol/transport and native CK GPIO/PWM/ADC sources against a register
fixture. It verifies default fail-closed behavior; invalid/unreviewed/conflicting
pins, timing, profile and epoch rejection; SPI configuration; input-only host
pins; PPS; hardware timer rollover reads; native command dispatch after CS rise;
previous-reply stability; PWM clock selection; ADC scaling metadata; malformed
whole-byte transactions; overflow recovery; lease expiry; and MISO high-Z stop.
The DM330030 variant also verifies its real descriptor, session establishment,
boot with SS held low followed by recovery, UART input preservation and op amp
disable. None of these tests is a physical measurement.

The fixture models selected register/FIFO effects. It does not execute actual
SPI silicon, reproduce CPU instruction timing, establish MISO electrical
tri-state, validate every ADC/PWM analog behavior, or prove physical safe output.
Exact vendor compile/link has its own generated evidence. Hardware loopback,
board electrical routing, a production durable epoch store, FRC timing, host flow control, short/long/
partial-bit CS, backpressure, overflow/underrun, power/reset replay and physical
GPIO/PWM/ADC response remain separately **NOT_RUN/unreviewed** until measured.
