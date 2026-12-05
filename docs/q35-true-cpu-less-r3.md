# PIC18F56Q35 / EV55P36A true runtime-CPU-less Port Extender R3

## Scope and status

For the public Development Preview, see the [reproduced checks and known
resource-screen failure](../experimental/q35-cpu-less/README.md). This is
experimental reference material; the exact-device implementation remains blocked.

R3 is a separate implementation. It does not replace:

- `q35_managed_port_extender` v1.1.0 / command protocol v2, which remains the
  behavioral and practical integration reference;
- `q35_hw_endpoint` v2.3, which remains the minimum-latency SPI/DMA reference.

R3 requires zero runtime CPU after initialization for valid commands, malformed
commands, parser recovery, PWM update arbitration, communication timeout, ADC
capture and MISO response. No ISR and no runtime polling are permitted.

`HIL_NOT_RUN` remains authoritative. This repository may contain complete,
tested reference RTL while the exact PIC18 CLB image is still blocked. A
flashable HEX is authorized only after an official Microchip CLB Synthesizer
image for exact PIC18F56Q35 is checked in with provenance and passes exact-XC8
and HIL gates.

## Why the existing CPU-less v2.3 cannot simply be extended

The v2.3 path commits the cyclic SPI DMA mailbox directly to PWM and GPIO. It
has no hardware approval point between received bytes and application outputs.
Consequently it cannot reject wrong length, wrong magic, wrong protocol version,
reserved-field violations or bad CRC before actuation, and it has no autonomous
communication lease or acceptance response.

R3 moves the transaction authority into a hardware protocol engine. The engine
observes SS, SCK and MOSI, independently realigns at every SS boundary, validates
an entire frame and emits one atomic commit decision. Dedicated peripherals
remain responsible for physical PWM, ADC conversion, data movement and the
lease timer so scarce CLB storage is not wasted recreating peripherals.

## Command: managed protocol v2

SPI is Mode 0, MSB first. Exactly 64 clocks shall occur while SS is low.

| Byte | Field | Requirement |
| ---: | --- | --- |
| 0 | magic | `0xA5` |
| 1 | sequence | host selected |
| 2 | flags | bit0 `OUTPUT_ENABLE`, bit1 `CLEAR_STICKY`; bits7:2 zero |
| 3 | GPIO image | desired RD7:RD0 image |
| 4 | PWM image | desired duty code |
| 5 | protocol version | `0x02` |
| 6 | reserved | `0x00` |
| 7 | CRC | CRC-8/ATM over bytes 0..6 |

Known command vector:

```text
A5 01 01 A5 80 02 00 5A
```

A short, long, wrong-field or bad-CRC transaction cannot update ACK, accepted
GPIO, accepted PWM or the lease. The next SS transaction starts from bit zero
without CPU or DMA-pointer repair.

## Response profile 1

The response transmitted in transaction N describes state accepted before N.
The engine calculates CRC over the actual first 56 MISO bits while they are
shifted, then transmits that CRC as the final byte.

| Byte | Field |
| ---: | --- |
| 0 | response magic `0x5A` |
| 1 | last accepted sequence |
| 2 | ADC[9:8] plus six status bits |
| 3 | accepted GPIO |
| 4 | accepted PWM |
| 5 | logical hardware-gated output image |
| 6 | ADC[7:0] |
| 7 | CRC-8/ATM |

Status bits are compatible with the managed implementation:

| Bit | Meaning |
| ---: | --- |
| 0 | OUTPUT_ENABLED |
| 1 | LEASE_ACTIVE |
| 2 | ADC_VALID |
| 3 | COMM_ERROR_STICKY |
| 4 | LEASE_EXPIRED_STICKY |
| 5 | PWM_BUSY |

Response byte 5 is deliberately named **logical output image**. It proves the
hardware gating decision but is not claimed to be an independent electrical
sample of PORTD. Exact pin-level readback requires an additional, independently
proven bridge and must not be inferred from an echoed accepted image.

ADC and status are snapshotted at transaction start. ACK/GPIO/PWM remain stable
until SS rises. If timeout or another safety-significant state change occurs
while SS is active, the response is aborted so the host cannot accept a valid
CRC over a mixed-state response.

## Hardware partition

```text
                         PIC18F56Q35

 SS/SCK/MOSI via PPS
          |
          v
 +------------------------+
 | CLB protocol authority |
 | length/fields/CRC       |
 | atomic accepted state  |
 | MISO + response CRC    |
 +----+---------+---------+
      |         |                       no runtime CPU
      |         +--> VALID ENABLE --> UTMR lease reload
      |                                |
      |                                +--> timeout --> safe gate
      |
      +--> accepted GPIO --> CLB/PPS or SRPORT/DMA --> RD7:RD0
      |
      +--> accepted PWM --> SRPORT/DMA --> PWM parameter register
                                      <-- apply-complete/PWM_BUSY

 SS boundary --> ADC trigger --> ADC complete --> DMA --> stable CLB inputs
```

The reference RTL exposes event-level bridge signals. Exact PPS, Signal Routing
Port, DMA, PWM and UTMR selectors must come from exact PIC18F56Q35 authority and
the generated CLB project; generic RTL names are not register-programming
claims.

## PWM commit semantics

A first accepted enabled command establishes the initial GPIO and PWM image. A
subsequent changed PWM image is accepted only when no previous PWM boundary
update is pending. Acceptance updates ACK, GPIO and the accepted PWM shadow as
one transaction and emits a hardware PWM-update request. `PWM_BUSY` remains set
until hardware reports apply completion.

While busy:

- a command repeating the accepted PWM may update GPIO and reload the lease;
- a command requesting another PWM value is rejected as a whole;
- the rejected command cannot change GPIO, ACK, sticky diagnostics or lease.

GPIO changes are logically atomic with acceptance. Physical PWM duty changes at
the PWM period/load boundary, exactly as in the managed implementation.

## Lease semantics

Only an accepted enabled command emits `lease_reload_pulse`. The exact device
shall connect that event to an UTMR one-shot or an equally deterministic
hardware timer. Timeout immediately disables the hardware output gate, clears
applied output state and latches `LEASE_EXPIRED_STICKY` without waking the CPU.

If timeout and a valid frame completion are observed in the same hardware clock,
timeout-safe processing occurs first and the accepted command then wins,
re-enables outputs and reloads a full lease. This matches the managed reference's
timer-first/EOS-second policy and is covered by regression tests.

## ADC semantics

The intended runtime-CPU-less path is:

```text
SS end --> ADC trigger --> conversion complete --> DMA --> stable CLB-visible data
```

The next transaction snapshots the latest completed ten-bit result. `ADC_VALID`
remains false until the bridge has delivered at least one completed conversion.
If exact PIC18F56Q35 routing cannot prove the ADC-to-CLB bridge, ADC telemetry is
a deployment blocker rather than permission to wake the CPU.

## CLB resource discipline

PIC18F56Q35 provides 128 Basic Logic Elements. R3 therefore keeps physical PWM
counting, the lease timer and ADC conversion outside the CLB. A generic Yosys
4-LUT result is only a necessary engineering screen; it is not equivalent to
Microchip BLE placement/routing. Official CLB Synthesizer fit and generated
image provenance are mandatory.

The A0-silicon policy remains fail-closed: direct `SDI1` is
forbidden. The historical R3 assumption that RB0 can feed `CLBINxPPS` directly
is invalid: [DS40002671B, Table 22-1](https://onlinedocs.microchip.com/oxy/GUID-0C48BD90-048C-4F4F-9800-5D5269497C89-en-US-5/GUID-409F9657-FA80-4B3B-BBF6-40EF03D91779.html)
allows ports A/C/D for the 48-pin CLB inputs, excluding port B. No alternative
exact-device MOSI route has been verified in this snapshot. Routing is
`BLOCKED_UNRESOLVED`; the flashable builder and provenance verifier reject the
legacy route label even if deployment authorization is otherwise set. Future
route approval requires independent review of the physical mapping and its
exact-device evidence; changing a provenance label does not establish legality.

## Verification gates

Architecture authority requires all of the following:

- deterministic Python behavioral model and randomized invalid-frame corpus;
- RTL simulation of valid, invalid, short, long, recovery, busy, timeout,
  timeout/commit coincidence, delayed response and ADC behavior;
- generic synthesis/resource evidence;
- source scans proving no runtime ISR or polling path;
- exact PIC18F56Q35 DFP-family symbol inspection;
- exact-XC8 boundary compile with no deployable HEX claim;
- deployment-boundary verification that remains blocked until generated CLB
  source, header and provenance exist.

Deployment additionally requires:

- official exact-device CLB Synthesizer output;
- generated-source and tool/version/input hashes;
- exact-XC8 flashable build;
- adversarial review with no material open finding;
- physical EV55P36A HIL.

Until those deployment conditions are met, the correct status is
`BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE`, never “flashable” or “HIL complete”.
