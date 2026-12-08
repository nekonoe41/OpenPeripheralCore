# RCP over CAN FD: bounded ISO-TP transport

This module transports a complete, opaque RCP PDU over CAN FD. The dsPIC can
execute the RCP server/node functions itself. This is
different from the TC18 simulator's CAN peripheral node, EP9. No EP9 frame
format, new RCP decoder, MCU HAL, peripheral register or protected SDK is added.

The implementation is an independently written **normal physical addressing
ISO-TP subset**, with explicit bounds. Its host checks are evidence for this
implementation, not ISO 15765-2 certification, Linux interoperability, MCU
performance, an installed driver, or CAN hardware operation.

## Source and protocol boundary

`include/vhrc_can_transport.h` declares the driver/application boundary;
`src/vhrc_can_transport.c` implements it. `tests/test_can_transport.c` supplies
independent byte vectors and a deterministic two-peer driver model.

ISO-TP already defines single frames, first/consecutive frames and receiver flow
control. We use those encodings rather than introduce a private fragmentation
header. The public Linux documentation describes normal addressing, CAN FD link
options, block size, STmin and error behavior [S1]. The byte encodings and CAN FD
short/escaped-SF behavior were also checked against the primary Linux v6.12
implementation [S2]. That source was read as an interoperability reference;
its implementation and tests were not copied or incorporated.

The pinned TC18 simulator defines `RCP_MAX_FRAME=1500`, and its existing codec
accepts an AVTPDU, excluding the Ethernet header [S3]. One submitted transport
PDU is one such complete byte sequence. RCP sequence numbers, transaction
numbers, payload CRC, configuration validation, ACK/results, node behavior
and replay policy remain above this layer. A CAN fragment is never passed to
the RCP decoder as a complete request.

## Implemented profile

| Property | Contract |
| --- | --- |
| Addressing | ISO-TP normal, physical 1-to-1; configured TX/RX CAN ID pair |
| Identifier width | Both IDs use 11 bits or both use 29 bits; numeric IDs exclude driver flag bits |
| Link type | CAN FD only; configurable outgoing BRS; incoming BRS/ESI are metadata, not payload |
| TX_DL | 64 bytes maximum; incoming multi-frame FF must also use 64 bytes |
| PDU length | 1..`config.max_pdu`, bounded by `VHRC_CAN_TRANSPORT_MAX_PDU` (default 1500) |
| FF encoding | 12-bit length; 32-bit-length oversized FF is recognized and rejected with Overflow |
| Concurrency | One outgoing PDU and one incoming assembly per object, with independent state |
| Memory | Embedded TX/RX buffers; no dynamic allocation or hidden PDU queue |
| Flow control | Receiver emits CTS or Overflow; sender handles CTS, bounded WAIT and Overflow |
| Block size | 0 = unlimited block; otherwise new CTS required after each configured CF block |
| STmin | Outgoing CFs honor 0..127 ms and 100..900 us encodings; reserved received values use 127 ms |
| Local errors | Explicit argument/length/frame/sequence/flow/timeout/overflow/driver/clock/reset outcomes |
| Not implemented | Extended/mixed/functional addressing, broadcast discovery, automatic route negotiation, automatic application retries, >4095-byte PDUs, an Ethernet gPTP replacement |

`VHRC_CAN_TRANSPORT_MAX_PDU` can be changed consistently in every translation
unit, within 63..4095. A smaller limit is a narrower profile, not permission to
truncate larger RCP messages. All lengths are checked before payload copies.
The default host build measured `sizeof(vhrc_can_transport)=3256`; that includes
both 1500-byte buffers and metadata and is **not a target ABI/RAM measurement**.

### Physical CAN data length and DLC

`vhrc_can_frame.len` is the actual data-byte count. It is not a DLC code.
The exact conversion helpers reject nonrepresentable lengths; transmit encoding
internally rounds only when it also fills the resulting padding bytes.
This distinction follows the documented CAN FD driver boundary [S4].

| DLC code | Actual CAN data bytes |
| --- | --- |
| 0..8 | 0..8 |
| 9, 10, 11, 12, 13, 14, 15 | 12, 16, 20, 24, 32, 48, 64 |

The module emits the shortest legal physical CAN FD length needed by each frame:

| PDU/frame case | PCI | Data capacity and transmitted length |
| --- | --- | --- |
| SF, PDU 1..7 | One byte: `0x0L` | `1+L` physical bytes |
| SF, PDU 8..62 | Two bytes: `0x00, L` | `2+L`, rounded to a legal CAN FD length |
| FF, PDU 63..4095 | Two bytes: `0x1H, L` | 62 PDU bytes; physical length 64 |
| Non-final CF | One byte: `0x2S` | 63 PDU bytes; physical length 64 |
| Final CF | One byte: `0x2S` | Remaining PDU bytes, rounded to a legal physical length |
| FC | `0x30/0x31/0x32, BS, STmin` | Three physical bytes; this receiver emits only CTS/Overflow |

`H/L` denote the 12-bit length split and `S` is the modulo-16 CF sequence,
starting at one. Unused transmitted bytes inside the physical data length have
`config.pad_byte`. Optional receive checking validates the unused bytes' value;
it accepts legal additional padding, not just this sender's minimum length.
An incoming SF of more than eight physical bytes requires the FD escape form.

For example, the independent 100-byte receive vector is FF `10 64` plus bytes
0..61, CTS `30 03 f1`, then CF `21` plus bytes 62..99 padded to 48 physical bytes.
The 1500-byte default maximum uses FF `15 dc` and 23 CFs; sequence wraps through
15 to zero. These are ISO-TP wire vectors, not a second private packet format.

## Driver and application integration

1. Allocate a transport object and configure an exclusive ID pair and bounds.
   The platform owns controller setup, bit timing, RX filters, bus state and
   interrupt serialization. A peer's TX ID must equal the other's RX ID.
2. Call `init` with a monotonic microsecond clock value. All calls for an object
   must be serialized. This module does not establish an IRQ/thread-safety proof.
3. Call `submit` with the complete PDU. `OK` means it was copied into the static
   TX buffer; the source can then be reused. `BUSY` leaves the accepted PDU
   unchanged. Zero length and over-capacity input are rejected before copy.
4. Call `poll` regularly. It offers at most one frame to `send_frame`, prioritizing
   pending flow control. The driver copies that frame before returning:
   positive = accepted; zero = busy without acceptance; negative = driver fault.
5. For an accepted frame, later call `tx_complete` once with its token and the
   actual local transmission outcome. There is only one accepted, outstanding
   driver frame per object. A duplicate/stale token is ignored. The driver must
   not invoke completion recursively inside `send_frame`.
6. Deliver validated incoming CAN frame metadata and bytes with `receive`.
   An unknown ID/identifier width is ignored. A partial assembly is never exposed
   to the application; `on_pdu` runs only after a complete, valid length/sequence.
7. Copy the callback's borrowed PDU if it must outlive the callback. `submit` is
   permitted from `on_pdu`/`on_event`, using the current clock value, so an RCP
   response can be queued. Other recursive transport calls are not permitted.

Completion notifications may be delayed relative to an incoming FC. The sender
accepts a valid FC after the corresponding FF/block-ending CF was accepted by
the driver, but does not release the next frame until local completion arrives.
Incoming CFs may likewise arrive after the driver's FC acceptance and before its
completion callback. This is tested; it does not prove arbitrary IRQ races safe.

`VHRC_CAN_TX_RESULT/OK` means that the last frame reported successful local
transmission. It is **not** a peer PDU-delivery acknowledgement, an RCP ACK,
node execution, or an application result. A receiver failure or lost final
frame can therefore require an application timeout. ISO-TP has no final positive
PDU acknowledgement in this profile; this transport does not retry an RCP command.

## Time, loss, failure and reset

All times are unsigned monotonic microseconds. Equal timestamps are allowed.
Backwards time latches a clock fault; reset may establish a new clock epoch.
Timeout comparisons use elapsed differences, so addition cannot overflow near
`UINT64_MAX`. Expiry occurs at `elapsed >= timeout`, before accepting a late CF.

- `send_timeout_us` bounds waiting for driver acceptance and awaiting accepted
  frame completion. The sender's mandatory STmin wait is excluded from the former.
- `fc_timeout_us` bounds waiting for peer FC after an FF or completed CF block.
  WAIT renews that timer but the total accepted WAIT count is bounded per PDU.
- `cf_timeout_us` bounds an active receive assembly after CTS's local completion
  and between CFs. An early CF can start that receive timer before the delayed
  completion callback; without such a CF, only the driver send timeout applies
  while CTS is pending. It must exceed the advertised STmin. A late/missing CF
  never causes delivery of an old or partially updated buffer.

STmin is enforced on transmitted CFs from the previous CF's local completion
to the next driver submission. Delayed driver notifications can lengthen this
gap. Polling frequency and controller arbitration can also increase latency;
no deadline or throughput claim follows. The advertised receive STmin is not
policed using software callback arrival gaps, which may reflect batching rather
than wire timing. Hardware timing validation belongs in the platform evidence.

A sequence mismatch, invalid frame/tail/padding, overflow or receive timeout
discards that receive assembly and reports an error. A new valid SF/FF replaces
an unfinished receive assembly with an interruption error. Subsequent orphan
CFs are ignored. The old buffer is never delivered as a successful new PDU.

Driver failure or an accepted frame's completion timeout latches a link fault,
fails active operations and stops transport processing. The platform must first
stop/cancel/drain the controller's old work and discard buffered old frames,
then call `reset`. Reset discards partial TX/RX and retains the token high-water
mark, so a delayed old completion cannot finish a new operation. It cannot
physically cancel a controller mailbox or remove a frame already on the bus.

There is no transport epoch or end-to-end message identifier on the selected
ISO-TP wire format. Repeated SFs are each delivered; CF repetition normally gives
a sequence error, but stale traffic with matching addressing/sequence cannot
always be distinguished after a restart. **Exactly-once or at-most-once RCP
execution is not a transport guarantee.** Preserve the RCP layer's stream,
sequence, transaction, replay and lifecycle rules, including after reset.

## RCP addressing and time stay above this module

The fixed CAN route does not itself reproduce Ethernet broadcast, logical MAC
identity, Ethertype multiplexing or synchronized time. An adapter must bind the
known peer to the logical RCP source/destination expected by its chosen profile;
CAN ID matching is routing, not sender authentication. No invented MAC field is
inserted into the RCP bytes by this module.

This transport carries only the declared opaque PDU. It does not pretend that
Ethernet gPTP packets, MAC timestamp registers or CAN arbitration timestamps are
interchangeable. Local timers can operate without synchronized clocks. Existing
RCP timed execution must keep its actual clock-validity conditions until a
separately supported synchronized-time source exists.

## Reproducible host checks

```sh
cc -std=c99 -O2 -Wall -Wextra -Werror -pedantic -Iinclude \
  src/vhrc_can_transport.c tests/test_can_transport.c -o /tmp/test_can_transport
/tmp/test_can_transport
```

The suite checks independent PCI vectors, every length 1..1500 under the default
build, bidirectional transfers, BS=0 and bounded blocks, CF sequence wrap, STmin
boundaries/reserved encoding, early FC, WAIT/Overflow, partial-buffer poison,
duplicate SF/CF, malformed lengths/padding, driver backpressure/failure,
timeouts, clock reversal and old tokens after reset. ASan+UBSan is also used for
the memory/undefined-behavior boundary; raw results are recorded by the project
runner. A successful host result is not a target timing measurement.

Linux interoperability should use a separately installed SocketCAN ISO-TP
node configured with `CANFD_MTU`, `tx_dl=64`, the reversed normal ID pair,
matching optional pad checks and a PDU limit covering the request [S1]. Compare
complete PDUs in both directions. This is an independent implementation oracle,
unlike only looping two copies of this module together. The public Peripheral Fabric workflow runs this independent peer check. Inspect its exact-commit result; unavailable vcan prerequisites remain BLOCKED, and no physical CAN validation is implied.

## Primary references

- [S1: Linux kernel ISO-TP documentation](https://docs.kernel.org/networking/iso15765-2.html),
  read 2026-12-08. Addressing, FC/BS/STmin, CAN FD link options and error scope.
- [S2: Linux v6.12 `net/can/isotp.c`](https://github.com/torvalds/linux/blob/v6.12/net/can/isotp.c),
  observed Git blob `16046931542a57cbf1e35c5d0c402db00cff1bd2`.
  `isotp_rcv_sf/ff/cf/fc`, `isotp_send_fc`, `isotp_fill_dataframe`: wire behavior
  reference only; not incorporated source or a claim of complete equivalence.
- [S3: TC18 simulator `core/rcp.h`](https://github.com/MicrochipTech/tc18-rcp-simulator/blob/9995c9526a13ea3bb8559a85e3de598a7201f800/core/rcp.h),
  fixed simulator HEAD `9995c9526a13ea3bb8559a85e3de598a7201f800`.
- [S4: Linux SocketCAN documentation](https://docs.kernel.org/networking/can.html),
  CAN FD driver support and byte-count/DLC boundary.

Normative ISO 15765-2:2024 is identified by the Linux documentation. The full
standard was not supplied or certified against here; the supported subset and
tests above state the actual evidence boundary.
