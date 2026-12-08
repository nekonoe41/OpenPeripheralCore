# Thin MCC CAN FD adapter: CK source-compatible, target unmeasured

2026-12-08. This directory maps the existing VHRC CAN frame callback to an
actual Microchip MCC `CAN_INTERFACE`. It does not add a second CAN driver,
initialize a controller, change peripheral registers, or run an external board.

## Exact upstream boundary

The inspected public example is
[`microchip-pic-avr-examples/dspic33ck-curiosity-canfd@06a7943e1c114f5853f7eab8d959fb4bbb57c98f`](https://github.com/microchip-pic-avr-examples/dspic33ck-curiosity-canfd/tree/06a7943e1c114f5853f7eab8d959fb4bbb57c98f).
Its generated headers identify **dsPIC33CK256MP508, CAN driver 1.1.1**.

| Actual file | Constraint used here |
| --- | --- |
| [can_interface.h](https://github.com/microchip-pic-avr-examples/dspic33ck-curiosity-canfd/blob/06a7943e1c114f5853f7eab8d959fb4bbb57c98f/dspic33ck-curiosity-canfd.X/mcc_generated_files/can/can_interface.h) | `CAN_INTERFACE` has `Transmit(unsigned, CAN_MSG_OBJ *)`, `TransmitFIFOStatusGet`, `Receive` and `IsBusOff`; this header needs no `xc.h` |
| [can_types.h](https://github.com/microchip-pic-avr-examples/dspic33ck-curiosity-canfd/blob/06a7943e1c114f5853f7eab8d959fb4bbb57c98f/dspic33ck-curiosity-canfd.X/mcc_generated_files/can/can_types.h) | Message ID, ID width, FD format, BRS, DLC code and borrowed payload pointer; no ESI or capture timestamp |
| [src/can1.c](https://github.com/microchip-pic-avr-examples/dspic33ck-curiosity-canfd/blob/06a7943e1c114f5853f7eab8d959fb4bbb57c98f/dspic33ck-curiosity-canfd.X/mcc_generated_files/can/src/can1.c) | `Transmit` copies bytes and requests TX; success means FIFO acceptance. `Receive` uses shared receive data and can clear overflow flags. `OperationModeSet` has no finite software deadline; this adapter never calls it |
| [can1.h](https://github.com/microchip-pic-avr-examples/dspic33ck-curiosity-canfd/blob/06a7943e1c114f5853f7eab8d959fb4bbb57c98f/dspic33ck-curiosity-canfd.X/mcc_generated_files/can/can1.h) | Board-specific exported driver and FIFO selection remain the board owner's responsibility |

Only the two real headers were staged in ignored `build/dspic_can_official/`
for the Host test. Their licenses remain in those downloaded headers. Neither
the headers nor the upstream driver implementation are vendored in this project.
The local adapter and tests are independently written against that public API.

## Owner wiring

`vhrc_mcc_can_send_frame` directly matches the transport/RCP port's driver
callback. `vhrc_mcc_can_receive_one` performs **one** native receive and copies
the borrowed payload before any later native receive. The board owner forwards
that complete frame through `vhrc_rcp_can_port_receive`, or through
`vhrc_can_transport_receive` when using the transport alone.

No timer is read or synthesized here. The owner supplies the same monotonic
microsecond time used by its transport/port. That service time is not a CAN
capture timestamp. The receive representation has no ESI-availability field;
the adapter leaves ESI unset because the upstream message object does not
expose it. Do not interpret that as an observed error-active transmitter.

After a real terminal TX event, the serialized owner performs:

```c
int effective_success;
int matched = vhrc_mcc_can_take_completion(&adapter, token, board_success,
                                          &effective_success);
if (matched == 1) {
    int status = vhrc_rcp_can_port_tx_complete(&port, token,
                                              effective_success, now_us);
    /* Stop dispatch on a negative status; preserve unknown RCP outcomes. */
}
```

This preserves the RCP wrapper's own fault latching. A stale or duplicate
completion returns zero and is not forwarded. One accepted frame can be pending
at a time; FIFO availability does not release its token. `send_frame` returns
zero for a full FIFO observed before submission. A nonzero native `Transmit`
status instead latches an error: native status 3 is ambiguous because it is
also the bitwise combination of DLC and BRS errors.

The board must serialize completion, receive and transport calls. IRQs may
latch event records, but must not call these functions concurrently or reenter
a transmit callback. RX must use a dedicated, properly filtered FD path:
classical/RTR frames cannot be passed as successful FD traffic by this adapter.
Native function work is bounded only by the selected generated driver and its
configuration; the adapter adds no retry/drain loop. This Host test is not a
WCET result for those native functions.

## Actual target gates that remain

The inspected `CAN_INTERFACE` has no success-completion callback carrying the
VHRC token. **The board still needs a verified TX completion source and token
mapping.** A successful native `Transmit`, available/empty FIFO, or lack of an
error must not be reported as successful completion. The adapter deliberately
leaves that board integration unimplemented; it cannot infer it portably.

The board must latch RX overflow, controller/system errors and terminal TX
failures before receive consumes/clears their evidence. It then calls
`vhrc_mcc_can_report_fault` and stops dispatch. Periodic
`vhrc_mcc_can_health` also latches bus-off when idle. These functions cannot stop
the controller, cancel a frame already accepted, undo a peer action, or recover
the bus. Before `reset_after_quiesce` and the port's own reset, the owner must
stop/cancel/drain old work, discard queued RX/stale events, and reset the RCP
session according to its existing policy. No automatic application retry occurs.

No target ELF, map, compiler, transceiver, bus rate, IRQ integration or hardware
run was validated here. The sample's configured native message RAM is separate
from VHRC transport/queue/core storage. A Host `sizeof` cannot establish fit in
the CK's RAM; use the exact target map, configured MCC FIFO sizes, stack bound,
and the chosen RCP core limits before making that claim. Compatibility with an
AK-generated interface needs its **own** real-header and target gates, including
an exact CAN-capable AK part. It is not implied by a similar API name.

## Host replay

For CI or a pinned external checkout, the minimal recorder verifies both
official header byte fingerprints before compiling and after running:

```sh
python3 targets/dspic_can/check_host.py --source-dir build/mcc-can-dependency --out build/mcc_can_host.json
```

`--source-dir` is an existing checkout/snapshot; the runner downloads nothing
and writes no files there. The JSON preserves compiler version, complete
commands, raw stdout/stderr, local source hashes and external before/after
hashes. Its verified upstream scope is the two headers, not an assertion that
an entire checkout is clean. The required commit is the one above.

| Header | Original LF SHA-256 | Git blob |
| --- | --- | --- |
| `can_interface.h` | `50ad58f9d44180f4e3188544f4006b131cc889cbe3b6999370099a79470ddcc5` | `5080f256061c9abbc86443dc21b79f8d31c92437` |
| `can_types.h` | `14323c198ab1295baf825db5f5c1ba42bee60c00331765727df92a050a6d7701` | `c22086546dd4858555e523a8c76243eb14f6cf27` |

The runner also accepts the exact CRLF versions produced by Git for Windows;
their distinct raw SHA-256 values are pinned in `check_host.py`. It verifies
the canonical LF Git blob as well. Other content or encoding changes fail.
The original files contain a one-byte copyright character in a comment;
silently transcoding a downloaded text view to UTF-8 changes their fingerprint.

To compile manually instead of using the recorder:

Place the two unmodified pinned upstream headers under
`build/dspic_can_official/`, then run from `experimental/peripheral-fabric/`:

```sh
cc -std=c11 -O3 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Iinclude -Itargets/dspic_can -Ibuild/dspic_can_official src/vhrc_can_transport.c targets/dspic_can/mcc_can_adapter.c targets/dspic_can/test_mcc_can_adapter.c -o build/test_mcc_can_adapter
build/test_mcc_can_adapter
```

The harness requires **428 checks** covering all 16 DLC codes, 11/29-bit IDs,
BRS, unsupported metadata, receive-buffer lifetime, FIFO busy versus driver
error, bus-off, fault persistence, stale completion tokens, reset and early peer
flow control. No initialize/mode-change/task callback is invoked. The reported
structure sizes describe only the compiler/ABI recorded by that run.

Use the exact-commit public CI logs and runner JSON for current outcomes. Target
timing and physical CAN remain untested.
