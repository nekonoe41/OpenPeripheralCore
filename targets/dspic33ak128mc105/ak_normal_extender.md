# dsPIC33AK128MC105 normal Port Extender image

This is a separate, owner-task polling SPI1 client (slave) image for the exact
48-pin **dsPIC33AK128MC105**. It is not the dsPIC33AK512MPS506 audio target.
The existing `ak_hal.c`, `ak_platform.c`, and master smoke boot are unchanged.
Do not link those master implementations into this image.

For a purchasable evaluation board, use the separate **MC106** target and
[Japanese wiring/programming guide](../../docs/evaluation/AK_EV74H48A_EV02G02A_JA.md).
EV02G02A mounts MC106; that firmware and its future HIL evidence do not validate
this MC105 target. MC106 shares the register implementation through explicit
exact-device adapters, with separate bonded-pin/PPS ranges and AN6 mapping.

## Default is deliberately unbound

`ak_normal_extender_board.c` supplies a zero/unreviewed descriptor and returns
zero from the fresh-session hook. The default executable records an error in
`ak_normal_extender_boot_status` and remains in an inert loop before pin,
clock, or peripheral changes. It is a compile target, not a flash-ready board.
No schematic or board routing has been invented.

A board owner must replace that translation unit and explicitly provide:

- A reviewed pin/electrical/peripheral-ownership profile, separate SS, SCK, SDI,
  SDO and active-high READY RP pins, and one non-conflicting pin per enabled
  GPIO/PWM resource
- Optional native GPIO token `AK_NORMAL_EXTENDER_GPIO_TOKEN`, push-pull digital
  input/output, no internal pulls; safe output level is explicit
- Optional SCCP1/OCM1 PWM, instance/channel 0/0, edge aligned, active high,
  inactive-low stop, frequency/duty/deadline; no motor-control PWM claim
- Optional ADC1 channel 0 mapped only to AN0/RA2/RP3 (package pin 8), 12-bit
  unsigned full scale 4095, external measured AVDD in microvolts, AVSS ground,
  source impedance/sampling review, and a whole-operation timeout
- Nonzero fresh boot/reinitialization session from a reviewed persistent
  counter/entropy strategy; a fixed compile-time value is unacceptable
- Lease and timeout values in **2 microsecond ticks**, with native operation
  timeouts shorter than the cooperative lease

RP validation uses only the actual device's bonded RP1–10, RP17–24,
RP33–40, and RP49–57. Duplicate transport/resource assignments are rejected.
The unit test's arbitrary assignments are host fixtures, never a board recipe.
All PPS writes are read-back checked. No code drives the host's SS or SCK.

## Hardware implementation and limits

SPI1 uses 8-bit MSB-first, ENHBUF=1, MSTEN=0, SSEN=1 and one of modes 0–3.
RPINR10 selects SDI1, SCK1 and SS1; SDO1 output function is 13. Hardware SS
controls client selection/MISO behavior; the driver samples the same physical
SS pin to identify frame boundaries. Overflow, underrun and frame errors are
reported to the shared transport, which rejects damaged frames. Reset and
RX drain happen only with SS high; drain is bounded by Timer1, not a loop count.
Stopping SPI disables it and returns SDO to input/high impedance.

This is task-context polling, not SPI ISR or DMA. The host must:

1. Wait for READY high before asserting SS and clock exactly 48 bytes
2. Provide SS-low setup and SS-high hold gaps long enough for the owner to
   observe both edges; an entire missed pulse cannot be reconstructed
3. Keep SCK/inter-byte timing within a **measured** service-latency budget so
   the eight-element RX/TX FIFOs cannot overflow/underflow
4. Wait for the next READY before a new frame, including the recovery and
   potentially blocking GPIO/PWM/ADC service interval

There is no asserted maximum SCK or certified minimum gap until exact-board
scope/logic-analyzer measurements close those limits. READY is controlled by
the shared transport after reply preload and before pending native work. The
reply is the previous prepared snapshot; it is not same-frame execution.
A GPIO/PWM update or ADC conversion can consume its native deadline. A stalled
owner cannot enforce the cooperative lease; an independent safety watchdog or
external interlock is a separate board requirement.

The image requires the reset CPU clock: CLKGEN1 = FRC8 MHz, divider bypass,
no transition pending. It refuses an already enabled Timer1/SPI1/SCCP1/ADC1.
It does not change the CPU clock. Timer1 runs independently as a full 32-bit
free-running counter: standard peripheral clock = 4 MHz, prescaler 1:8,
PR1=0xffffffff, resolution 2 us, modulo wrap approximately 2.39 hours. No timer
ISR is needed; time advances during native blocking calls. FRC oscillator
accuracy still bounds physical time/frequency accuracy. Clock changes and
sleep are outside this image profile.

PWM uses SCCP1 MOD=5 (buffered dual-compare), CLKSEL=0, prescalers 1/4/16/64,
OCM1 output function 24. Period is 2–65535 ticks, compare writes and sync are
bounded by the PWM deadline. Start/duty changes deliberately restart phase.
Zero/full duty use GPIO endpoints; stop disables SCCP and disconnects PPS to
confirmed inactive-low GPIO. Phase-continuous updates, center alignment,
complementary outputs, dead time and high-impedance stop are unsupported.

ADC exclusively owns PLL1 and CLKGEN6, and refuses pre-enabled/locked clock
resources. It uses the datasheet's FRC8 x80 = 640 MHz VCO, VCO /2 = 320 MHz
CLKGEN6 input and ADC internal /4 = 80 MHz. Clock switching, initial ADC
self-calibration and conversion waits use one whole-operation deadline each.
Failures disable ADC and owned clocks. STNDBY stays zero, ON enables ADC, and
MODE/OMODE is treated as read-only status. Reserved/test bits remain reset.
No gain compensation or analog-accuracy/HIL claim is made.

## Exact vendor authority and build

- [Microchip dsPIC33AK-MC_DFP 1.6.272](https://packs.download.microchip.com/Microchip.dsPIC33AK-MC_DFP.1.6.272.atpack), exact `p33AK128MC105.h`, linker script and device EDC/ATDF
- [DS70005539C family datasheet](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/DataSheets/dsPIC33AK128MC106-Family-Data-Sheet-DS70005539.pdf), exact 48-pin member; sections 11 (PPS), 12 (clock), 15 (ADC), 19.4.1.5.2 (SPI client), 23.1 (Timer1 clock), 24 (SCCP), table 37-40 (ADC TAD)
- The Timer1-specific table 23-2 explicitly selects standard peripheral clock
  despite a conflicting broad overview table. Use that module-specific authority
- Old ADC examples assign MODE=2, but the register description and DFP mark it
  read-only; this driver follows the register authority rather than that example

DFP archive SHA-256:
`78ebe13293e5ad17c8ed4fbc7680bcc9f02e1981bc44272bafd307e8f14c32c5`

Exact header SHA-256:
`0507d855d3d968e8f9302584c61946524bf9133ec21082c82e596c850f5f3040`

Use XC-DSC 4.00, `-mcpu=33AK128MC105`, the exact pack's `xc16` directory
with `-mdfp`, and include `include`, `experimental/normal-port-extender`, and
this target directory. Sources:

- `ak_normal_extender.c`, `ak_normal_extender_hal.c`,
  `ak_normal_extender_board.c`, `ak_normal_extender_main.c`, `ak_config_bits.c`
- `src/core/time.c`, `src/core/pwm_math.c`, `src/core/adc_math.c`
- `experimental/normal-port-extender/port_extender.c`, `pe_spi_transport.c`

Never include `pwm_unsupported.c` or the normal master HAL/platform/smoke files.
The full real driver is compiled even when the board descriptor is unbound.

## Regression evidence boundary

`tests/port_extender/ak_register_driver.c` links the actual target code against
exact-DFP-derived register-layout fixtures. It checks unresolved/conflicting
profiles, pin/PPS/SS directions, all SPI modes, FIFO preload, real frame transport,
GPIO/PWM/ADC command composition, GPIO endpoints, short/error rejection,
Timer1 wrap, cooperative lease, stop/MISO release and bounded SPI/PWM/ADC/PLL
failure paths. The mock advances a simulated hardware timer; production reads
TMR1 directly. This is host/register evidence, never physical HIL.

Run `python3 tests/port_extender/ak_generate_register_mock.py DFP_ROOT --check`
in the exact vendor gate to verify the fixture against the real pack. The
fixture retains Microchip attribution and Apache-2.0 license/notice. Host GCC
also syntax-checks all four production units against the unmodified exact
vendor header. Exact XC-DSC compile/link remains a separate CI result. Physical
SPI timing, pin electrical levels, ADC accuracy, PWM waveform, reset/lease
behavior, session persistence and watchdog/interlock evidence remain open.
