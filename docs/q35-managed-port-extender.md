# PIC18F56Q35 / EV55P36A managed Port Extender

## Why this mode exists

The existing `q35_hw_endpoint` v2.3 is intentionally retained as the minimal
hardware-only benchmark. It is excellent for measuring the lower bound of
SPI-to-output latency, but its wire contract is not the preferred production
Port Extender contract:

- a non-four-byte transaction can desynchronize the cyclic mailbox until reset;
- there is no command CRC or structural validation before outputs are changed;
- MISO is not driven, so the host cannot confirm applied state or read ADC/status;
- the sequence byte is opaque;
- communication loss leaves the last output image asserted indefinitely.

Managed mode trades one short end-of-frame ISR and a 10 ms safety tick for
recoverable framing, command validation, readback, explicit output arming and a
communication lease. The full-state process-image model is deliberately kept:
for a Port Extender this is simpler and more deterministic than a register or
partial-mask command language.

Managed implementation v1.1.0 closes a post-merge audit gap in v1.0.0: the
protocol version is now carried and validated explicitly on MOSI rather than
existing only as a compile-time constant. Because byte 5 was required to be
zero/reserved by the original protocol-v1 wire contract, this incompatible wire
change is deliberately **protocol version 2**, not a silent mutation of v1.
The wire frame remains eight bytes.

This makes cross-version use fail closed in both directions. A protocol-v1 host
sends zero in byte 5 and is rejected by v2 as `BAD_VERSION`; a v2 host sends
`0x02` in byte 5 and the original v1 implementation rejects that byte as a
non-zero reserved field. Neither mismatch can commit outputs or feed the lease.

## Exact board binding

| Function | EV55P36A / PIC18F56Q35 |
| --- | --- |
| SPI1 SDI / host MOSI | RB0 |
| SPI1 SDO / host MISO | RB1, PPS output `0x1B` |
| SPI1 SCK | RB2 |
| SPI1 SS | RA7, active low |
| GPIO output process image | RD7:RD0 |
| PWM1 S1P1 | RF4 |
| ADC | RF0 / ANF0 |

SPI is Mode 0 and full duplex. RB1 remains input in TRIS so the SPI Client SDO
is tri-stated while SS is inactive and driven by SPI1 while SS is active.
RF4 remains high-impedance until a valid command explicitly enables outputs.

## Fixed 8-byte command: protocol v2

One active-low SS transaction always carries exactly eight MOSI bytes:

| Byte | Field | Meaning |
| ---: | --- | --- |
| 0 | magic | `0xA5` |
| 1 | sequence | host-selected 8-bit sequence |
| 2 | flags | bit0 `OUTPUT_ENABLE`, bit1 `CLEAR_STICKY`; bits7:2 must be zero |
| 3 | GPIO image | desired RD7:RD0 bitmap |
| 4 | PWM image | desired 8-bit PWM duty code |
| 5 | protocol version | must be `0x02` |
| 6 | reserved | must be `0x00` |
| 7 | CRC | CRC-8/ATM over bytes 0..6 |

CRC parameters are poly `0x07`, init `0x00`, non-reflected, xorout `0x00`.

A valid frame with `OUTPUT_ENABLE=1` replaces the complete GPIO/PWM process
image and reloads the 100 ms communication lease. A valid frame with
`OUTPUT_ENABLE=0` immediately disables PWM, leaves RF4 high-impedance, drives
the GPIO safe image (`RD7:RD0=0`), and leaves the lease inactive.

There is intentionally no partial-update opcode. A host wanting to change one
field keeps a local desired-state shadow and sends the entire image. Retried
frames are idempotent; duplicate sequence values are accepted and can refresh
the lease.

Invalid magic, flags, protocol version, reserved byte, CRC, malformed length or
SPI framing never change outputs and never reload the communication lease.

### Known command vector

```text
A5 01 01 A5 80 02 00 5A
```

means protocol version `0x02`, sequence `0x01`, outputs enabled, GPIO `0xA5`,
PWM `0x80`; CRC is `0x5A`.

## Fixed 8-byte response

The eight MISO bytes shifted during transaction N are the response prepared
after transaction N-1. This one-transaction pipeline avoids a turnaround phase.

| Byte | Field | Meaning |
| ---: | --- | --- |
| 0 | magic | `0x5A` |
| 1 | ack sequence | sequence of the last accepted command |
| 2 | status + ADC high | bits7:6 = ADC[9:8], bits5:0 = status |
| 3 | applied GPIO | accepted GPIO shadow |
| 4 | applied PWM | accepted PWM shadow |
| 5 | PORTD sample | physical GPIO-port readback |
| 6 | ADC low | ADC[7:0] |
| 7 | CRC | CRC-8/ATM over bytes 0..6 |

Status bits in byte2:

| Bit | Meaning |
| ---: | --- |
| 0 | OUTPUT_ENABLED |
| 1 | LEASE_ACTIVE |
| 2 | ADC_VALID |
| 3 | COMM_ERROR_STICKY (version, CRC, length, SPI framing or MISO underflow) |
| 4 | LEASE_EXPIRED_STICKY |
| 5 | PWM_BUSY (current buffered PWM load is still pending) |

The first response after boot has `ack_sequence=0xFF` and outputs disabled.

A host confirms command N by issuing transaction N+1 and matching
`ack_sequence`. For robust bring-up or recovery, use a sequence different from
the last observed ACK and also confirm the returned applied GPIO/PWM/status
against the desired image. If the returned response CRC is invalid, discard the
response and retry the desired full image.

If a command requests a **different PWM duty** while the previous PWM `LD` is
still pending, the frame is structurally valid but is **not accepted**: GPIO,
PWM, sequence ACK and lease remain unchanged. The next response keeps the old
`ack_sequence` and reports `PWM_BUSY`. The host simply retries the same full
process image after a delay. A GPIO-only change that repeats the currently
applied PWM value is not rate-limited by PWM `LD` and can be accepted while the
PWM load is pending.

This behavior enforces the exact Q35 data-sheet rule that PWM parameter
registers must not be changed after `LD` is set until hardware clears `LD`.

## Recoverable framing

RX DMA uses a nine-byte destination for an eight-byte wire frame.

- after exactly eight received bytes the DMA destination counter is `1`;
- the ninth byte causes the destination counter to reload and sets
  `DMA1DCNTIF`;
- `DSTP=1` then disables further DMA start requests.

At SS rising, the EOS ISR accepts a frame only when the destination counter is
`1`, no destination reload occurred, there was no RX overflow and no SS fault.
SPI is then disabled, its FIFOs are cleared, RX/TX DMA is rearmed from their
base addresses and SPI is enabled again. Therefore a short or long transaction
does not poison the next transaction.

TX DMA is an eight-byte one-shot (`SSTP=1`) from the prepared response buffer to
`SPI1TXB`. A host clocking too many bytes will eventually cause TX underflow;
the command is rejected by the RX length guard and `COMM_ERROR_STICKY` is
reported on the next valid exchange.

## Output commit

Unlike hardware-only v2.3, unvalidated wire bytes never reach application
outputs. The EOS ISR first stops SPI and copies the eight DMA bytes into a local
process-image snapshot. Validation and commit use only that stable snapshot.

For the first accepted `OUTPUT_ENABLE=1` command, PWM is configured while
RF4 is still high-Z, the PWM module is enabled with the requested duty, then
RF4 is connected as an output. For subsequent accepted images:

- unchanged PWM value: only GPIO needs updating and can proceed immediately;
- changed PWM value with `LD=0`: write the new buffered PWM parameter, request
  `LD`, then update GPIO;
- changed PWM value with `LD=1`: reject as `PWM_BUSY`, with no partial commit.

GPIO becomes visible after the CPU write. A changed PWM becomes visible at its
next PWM period boundary. They share one accepted logical process image but are
not physically simultaneous. `applied PWM` is the accepted PWM shadow; while
`PWM_BUSY=1`, the physical PWM boundary update is still pending.

## 100 ms communication lease

Timer0 generates one interrupt every 10 ms. Ten ticks form the nominal 100 ms
lease; physical timing remains a HIL measurement item because the free-running
tick phase quantizes expiry around the nominal interval.

Only an accepted `OUTPUT_ENABLE=1` frame reloads the lease. CRC errors, wrong
length, wrong magic, wrong protocol version, reserved-field violations and
PWM-busy rejections do not feed it. If the lease reaches zero, PWM is disabled,
RF4 becomes high-Z, RD7:RD0 is forced low and `LEASE_EXPIRED_STICKY` is latched.

A valid and accepted command with `CLEAR_STICKY=1` clears sticky diagnostic bits
before the next response is built. A busy-rejected command has no side effects,
including no diagnostic clear.

## ADC

RF0/ANF0 remains tied to the SPI SS rising edge through `ADACTPPS`. At EOS
service the firmware captures the latest completed 10-bit `ADRES` value, if
available, into a response shadow. `ADC_VALID` distinguishes the initial
pre-conversion response.

The ADC sample carried by MISO is therefore a status/readback sample, not a
same-transaction conversion result.

## CPU / DMA split

- DMA1: SPI1RXB -> 9-byte RX storage, overflow-sentinel one-shot
- DMA2: 8-byte response -> SPI1TXB, one-shot
- CPU ISR at EOS: snapshot, validate, apply accepted process image, build next
  response, rearm framing
- Timer0 ISR: 10 ms lease tick
- main loop: Idle

`MVECEN=0` is retained from the Q35 image and `IPEN` is explicitly held at zero,
so the enabled SPI1 and Timer0 sources share the single legacy ISR. DMA remains
higher in the system arbiter than the ISR, so the final RX byte is drained
before EOS service observes the DMA counters.

This intentionally differs from the zero-CPU benchmark. For the Port Extender,
bounded CPU service at transaction boundaries buys framing recovery and safety
without per-byte interrupt load.

## Host timing and retry rule

No READY pin is added. During pre-HIL bring-up the host shall keep SS high for
at least **100 us** between transactions. This is a conservative integration
value, not a characterized electrical limit. HIL shall measure and reduce the
minimum safe inter-frame gap and determine the maximum full-duplex SCK.

The normal host loop is:

1. keep a local full desired GPIO/PWM image;
2. transmit protocol version 2 with the image, a sequence and valid CRC;
3. on the following exchange, accept success only when response CRC is valid,
   `ack_sequence` matches the outstanding sequence and returned applied state
   is consistent with the desired image;
4. if ACK does not advance and `PWM_BUSY` is set, retry the identical image;
5. if ACK does not advance for any other reason, inspect `COMM_ERROR_STICKY`
   and retry/recover without changing the desired-state shadow.

Use `tools/q35_managed_frame.py` for command generation and response decoding.

## HIL boundary

Static tests and exact XC8/DFP builds are not physical qualification.
`HIL_NOT_RUN` remains in force until EV55P36A measurements prove at least:

- short, exact and long transaction recovery;
- valid/invalid CRC and wrong-version behavior;
- one-frame-delayed MISO response and no underflow at the chosen host gap/SCK;
- first-enable and explicit-disable RF4 high-Z behavior;
- PWM-busy reject/retry behavior across a period boundary;
- nominal 100 ms lease fail-safe timing and tick-phase bounds;
- repeated GPIO/PWM updates and output readback;
- ADC status/readback;
- reset and initialization fail-safe behavior.
