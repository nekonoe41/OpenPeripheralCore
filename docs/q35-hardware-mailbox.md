# PIC18F56Q35 EV55P36A hardware-only SPI mailbox

## Authority and version

**Implementation v2.3.0** retains wire protocol v1 and closes the PWM load-source
authority against the exact PIC18F26/46/56Q35 data sheet **DS40002671A**.

A temporary audit downloaded the exact Microchip PDF (SHA-256
`76d5f16d818098f4ca74d2e015e81058ca12694b803284c6df8353d94b8efdd2`)
and extracted page 552. The exact `PWMxLDS[3:0]` table is:

| LDS | Source |
| ---: | --- |
| `0x0` | Auto-load Disabled |
| `0x1` | PWMIN0PPS |
| `0x2` | PWMIN1PPS |
| `0x3..0xA` | CLC1_OUT .. CLC8_OUT |
| `0xB` | DMA1_Destination_Count_Done |
| `0xC` | **DMA2_Destination_Count_Done** |
| `0xD` | ZCD1_OUT |
| `0xE` | Reserved |
| `0xF` | Auto-load Disabled |

Therefore `0x0D` is **not** DMA3 on PIC18F56Q35. v2.3 assigns DMA2 to
the PWM-duty commit and sets `PWM1LDS=0x0C`, so the completion of the duty
write requests the buffered PWM load directly. DMA3 performs the GPIO commit;
DMA4 is not consumed.

The endpoint remains target-private under
`targets/pic18f56q35/experimental/`; the portable `mcu_hal_*` contract is
unchanged. Static and exact-XC8 evidence are pre-HIL only. Physical authority
remains **`HIL_NOT_RUN`**.

### Revision history

- **v1:** superseded; incorrect protected PPS/priority lock terminal writes.
- **v2.0.0:** corrected protected writes and DMA setup order, but used an
  adjacent-family assumption that `PWM1LDS=0x0D` meant DMA3 completion.
- **v2.1.0:** added fail-safe shutdown, debugger-only diagnostics, stronger
  evidence gates, and main-push CI; the PWM selector assumption remained.
- **v2.2.0:** conservatively bypassed PWM1LDS and used DMA4 to set `LD`; this
  removed the bad selector but spent an extra DMA and retained a chained
  interrupt-request path.
- **v2.3.0:** exact PDF authority proves `0x0C=DMA2_Destination_Count_Done`;
  DMA2 is the PWM consumer, DMA3 is GPIO, PWM auto-load is direct, and DMA4 is
  free again.

## Exact board binding

| Function | EV55P36A pin | Implementation v2.3 |
| --- | --- | --- |
| SPI1 SDI (host MOSI) | RB0 | used |
| SPI1 SCK | RB2 | used |
| SPI1 SS | RA7 | used, active-low |
| SPI1 SDO (host MISO) | RB1 | reserved; not driven |
| GPIO hardware bank | RD0..RD7 | dedicated outputs |
| PWM1 S1P1 | RF4 | output |
| ADC | RF0 / ANF0 | fixed analog input |

## Wire protocol v1

Exactly four bytes are sent under one active-low SS transaction:

| Byte | Meaning |
| ---: | --- |
| 0 | `RD7:RD0` output bitmap |
| 1 | PWM duty code, `0x00..0xFF` |
| 2 | reserved, host sends `0x00` |
| 3 | sequence/opaque byte retained in the mailbox |

A non-four-byte transaction remains a protocol violation and may desynchronize
the cyclic mailbox until reset.

## Hardware data path

```text
SPI1 RX / RB0
    |
    | SPI1RX request 0x34 per byte
    v
DMA1 -> rx_frame[4]
    |
    | DMA1DCNT request 0x19 after byte 4
    +----------------------+----------------------+
    |                                             |
    v                                             v
DMA2                                           DMA3
rx_frame[1]                                    rx_frame[0]
    |                                             |
    v                                             v
PWM1S1P1H                                      LATD
    |
    | DMA2_Destination_Count_Done
    | PWM1LDS = 0x0C
    v
PWM1 buffered load request
    |
    v
visible duty update at a PWM period boundary
```

The priority order is `DMA1 > DMA2 > DMA3 > CPU`; DMA4 is unused by v2.3.
All used DMA channels are configured with `EN=0`, status flags are cleared,
priorities are established and protected, consumers are armed before DMA1, and
SPI is enabled last.

The exact data sheet states that parameter registers are double buffered and
that an external load request causes the new values to be copied at a PWM period
boundary. `PWM1S1P1L` remains zero and the host's 8-bit duty code is written to
`PWM1S1P1H`.

The ADC remains fixed to RF0/ANF0. `ADACT=1` selects the input routed through
`ADACTPPS`; RA7/SPI1 SS rising at end-of-frame is the intended hardware
conversion trigger. ADC timing remains a HIL measurement requirement.

## Fail-safe terminal behavior

`q35_hw_endpoint_safe_stop()` disables SPI, DMA1..DMA4, PWM and ADC, drives
RD7:RD0 low, and leaves RF4 high-impedance. Failure status is kept only in
`q35_hw_endpoint_terminal_status` RAM for debugger inspection; it is never
encoded onto application GPIO.

## CPU behavior

After successful initialization the CPU enters Idle with no ISR or polling
service for SPI/GPIO/PWM/ADC. The claim that the CPU stays uninvolved is still a
physical HIL gate.

## Static and exact-device gates

```bash
python3 tools/verify_q35_hw_endpoint.py \
  --output build/q35-hw-endpoint-v2/static-evidence.json
python3 tools/validate_board_profiles.py
python3 tools/verify_q35_hw_endpoint_dfp.py \
  --atpack /path/to/Microchip.PIC18F-Q_DFP.1.30.487.atpack
```

With XC8 and the exact DFP installed:

```bash
XC8_ROOT=/path/to/xc8 \
PIC18F_Q_DFP_ROOT=/path/to/Microchip.PIC18F-Q_DFP/1.30.487 \
python3 tools/build_q35_hw_endpoint.py
```

Expected evidence:

```text
build/q35-hw-endpoint-v2/q35_hw_endpoint_v2.elf
build/q35-hw-endpoint-v2/q35_hw_endpoint_v2.hex
build/q35-hw-endpoint-v2/q35_hw_endpoint_v2.s
build/q35-hw-endpoint-v2/build-evidence.json
```

An exact build is **not a HIL pass**.

## HIL checklist — authority remains `HIL_NOT_RUN`

1. Flash the exact-XC8 **v2.3.0** HEX and reset EV55P36A.
2. Keep DIO0->RA7/SS, DIO1->RB2/SCK, DIO2->RB0/MOSI and GND common.
3. Observe RD0 first; send `A4 00 00 01` then `A5 00 00 02` and verify Low -> High.
4. Move the observation wire to RF4; send `A5 80 00 03` and verify approximately
   50% PWM at the expected period.
5. Alternate frames repeatedly to prove DMA1 fan-out and repeated DMA2
   auto-load behavior.
6. Drive RF0 with a known in-range voltage and verify one ADC conversion per SS
   rising edge.
7. Measure latency, GPIO/PWM skew, ADC timing, maximum error-free SCK, VDD and
   VDDIO2, and retain WaveForms/Saleae/scope evidence with firmware SHA.

Until those physical steps are completed and reviewed, the endpoint remains
`HIL_NOT_RUN`.
