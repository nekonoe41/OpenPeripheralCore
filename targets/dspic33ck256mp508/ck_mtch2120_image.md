# DM330030 external MTCH2120 image

This separate evaluation image connects the existing normal Extender SPI link
to an external MTCH2120 controller through a small asynchronous I2C1 driver.
It does not contain the CK native touch acquisition library or call the native
blocking I2C implementation.

Build with `CK_NORMAL_EXTENDER_DM330030` and `CK_MTCH2120_TOUCH`. Use
`ck_mtch2120_board.c` and `ck_mtch2120_main.c` instead of the corresponding normal
board and main. Include `ck_mtch2120_i2c.c`, the MTCH2120 driver and common Touch
bridge, `src/core/touch.c`, the existing normal Extender transport/core and its
exact CK HAL/PWM/configuration composition. The board's `initialize_touch` hook
runs after native time/platform setup and returns the bound provider.

## Wiring authority

The board binding uses default I2C1 routing with `ALTI2C1=OFF`:

| Signal | DM330030 Rev.2 | EV64Z42A Rev.2 J6 |
| --- | --- | --- |
| SCL1 | J1-15, RB8 / RP40 | Pin 2, EXT_I2C_SCL |
| SDA1 | J1-24, RB9 / RP41 | Pin 3, EXT_I2C_SDA |
| External-host 3.3 V reference | J1-2, +3.3 V | Pin 1, VDD_EXT_HOST |
| Common ground | J2-49 or J2-50, GND_D | Pin 7, GND |
| Interrupt | No CK connection; driver polls | Pin 4, EXT_INTR |
| Reset input | No CK GPIO connection | Pin 5: add 10 kΩ to J6-1 |
| Unused GPIO12 | No CK GPIO connection | Pin 6: add 10 kΩ to J6-7 |

The [DM330030 guide DS50002859A](https://ww1.microchip.com/downloads/en/DeviceDoc/dsPIC33CK-Curiosity-Development-Board-Users-Guide-DS50002859A.pdf)
contains the connector tables and schematics. Keep mikroBUS sockets empty;
SDA1 shares the mikroBUS A reset net. Add one 4.7 kΩ resistor from SCL/J6-2 to
J6-1 and another from SDA/J6-3 to J6-1. Do not connect 5 V pull-ups to the CK
board. I2C peripherals own the open-drain operation; the binding makes RB8/RB9
digital inputs. J1-2 supplies only the external interface reference/translator
and pull-ups in this plan; it does not power the entire evaluation kit.

EV64Z42A authority is the visually reviewed
[official schematic](https://ww1.microchip.com/downloads/aemDocuments/documents/TXFG/ProductDocuments/BoardDesignFiles/MTCH2120-Evaluation-Kit-Schematics.PDF),
SCH 02-01153 revision 2, PCB 04-12218 revision 2, dated 2024-10-22, sheets 2
and 3, together with [DS50003775B](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU08/ProductDocuments/UserGuides/MTCH2120-EvaluationKit-UserGuide-DS50003775.pdf)
section 3.2. Apply this map only to that board revision.

Prepare this USB-powered, 3.3 V configuration with power disconnected:

1. Isolate the onboard SAMD21 host by opening all five default J5-to-J4
   connections: J17 (host supply), J16 (SCL), J15 (SDA), J13 (INT) and J12
   (RESET). This is the trace/solder-jumper rework described by the user guide.
2. Connect corresponding pins 1–5 of J3 to J4, using the guide's solder bridges
   or fitted headers. Pin 1 selects external-host voltage for VDD_LT; pins 2–5
   select external SCL, SDA, INT and RESET. Do not leave both host routes closed.
3. Fit the otherwise unmounted J6 external-host header and wire the table above.
   Add the two I2C pull-ups and the reset pull-up. R19 pulls the direction pin
   of reset translator U3 high; it does **not** pull up its A-side reset input,
   so J6-5 must not be left floating. INT is an output and can remain unconnected.
4. Set EV64Z42A J7 to pins 1–2 so its USB VBUS supplies VIN. Leave J7 pin 3
   disconnected; this prevents CK's VDD_EXT_HOST from powering kit VIN.
5. Set EV64Z42A J8 to pins 2–3, selecting its regulated 3.3 V for VDD_MCU.
   Fit the J10 pins 1–2 shunt to supply VDD_MTCH2120 through the current link.
   Keep J11 at pins 2–3 for the default grounded shield and all twelve buttons.
6. Retain R20 (100 kΩ to GND) and unmounted R21 on ADD_SEL, selecting address
   `0x20`. Keep R27–R38 fitted to use the onboard button electrodes.

R23/R24 are existing 4.7 kΩ pull-ups on the MTCH side of I2C level translator
U5, connected to VDD_MCU. Existing R9/R10 are on the internal-host side and
become isolated after J15/J16 are opened, which is why the external CK side
needs its own two pull-ups. Opening J17 also keeps the two boards' regulator
outputs from being directly tied together. Power each board through its own
normal USB supply and connect their common ground before evaluating signals.

These are reviewed wiring instructions, not performed hardware modifications.
Confirm isolation/continuity and both 3.3 V rails after physical rework. The
firmware reports the first four already-enabled physical buttons. It does not
disable other electrodes or imply a native slider/wheel capability.

## Cooperative timing and recovery

At FRC 8 MHz, FP/FCY is 4 MHz. The
[DS70005349K family data sheet](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/DataSheets/dsPIC33CK256MP508-Family-Data-Sheet-DS70005349.pdf)
section 18, equation 18-1 gives approximately 97–98 kHz for BRG=18 and its
typical propagation delay. This conservative standard-mode setting requires
measurement on hardware; it is not copied from the unrelated native driver's
baud-rate constants.

The initialization hook provides a one-time 300 ms settling interval before
the first START. The MTCH2120 boot figure is 250 ms typical, so 300 ms is an
evaluation choice, not a proven maximum boot time. A device still unavailable
after bounded retries reports a failure.

One foreground I2C poll performs at most one SFR phase: START, byte, repeated
START, receive, ACK/NACK or STOP. No phase uses a wait loop. The SPI owner must
drain its FIFO and invoke bounded input progress every foreground cycle,
including when CS is low. I2C uses separate pins and must continue during the
384 ms, 48-byte SPI frame at the initial 1 kHz clock. Stalling I2C for an entire
SPI frame would make acquisition depend on host command timing.

The transport has a 500 ms whole-transaction native deadline. The device driver
has a separate 1 s whole-operation deadline including all register transfers
and retries. Neither deadline is restarted by a stalled phase. Sample maximum
age is 1.5 s. These conservative evaluation budgets do not establish measured
worst-case execution time or response time.

NACK attempts STOP before releasing the controller. Arbitration/collision,
overflow, timeout and cancellation restore the configured peripheral without
waiting. Errors remain distinct. Restoring the MCU peripheral is not proof that
an externally held-low bus is recovered; the next attempt waits for both lines
high under its deadline. No automatic nine-clock bus clear or slave reset is
performed. The common bridge retains terminal failure until explicit recovery.

## Evidence

`tests/port_extender/ck_mtch2120_test_i2c.c` and its independent register mock
exercise read/write byte order, repeated START, final NACK, STOP, every transmit
NACK position, collisions, overflow, all phase stalls, time wrap, cancel/reuse,
startup settling, pin/clock drift and progress while SPI remains selected.

The new source files and combined image compile/link with XC-DSC 4.00 and
Microchip.dsPIC33CK-MP_DFP 1.16.521 for the exact dsPIC33CK256MP508. This is
static evidence only. Physical wiring, MTCH boot behavior, pull-ups, bus
waveforms, concurrent SPI throughput, noise immunity and HIL are unverified.
