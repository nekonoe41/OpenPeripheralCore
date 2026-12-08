# Normal Port Extender: exact slave and evaluation images

> **Development Preview — experimental, hardware unverified.**
> Vendor build status must be read from evidence for the exact candidate source.
> Physical programming, electrical/timing measurements and HIL are NOT_RUN.
> Windows USB transport operation is NOT_RUN.

[評価ボードで始める（日本語）: 構成選択・ビルド・配線・SPIホスト評価](START_HERE_JA.md)

Status: **experimental service plus three actual, separate SPI-slave image
implementations**: PIC32CM1216MC00048, dsPIC33CK256MP508 and dsPIC33AK128MC105.
These remain separate from the Q35 I/O service images. They consume
OpenPeripheralCore's GPIO, PWM, ADC and time contracts. No stabilized generic Extender HAL API is introduced.

The `mc`, `ck` and `ak` generic images retain unresolved providers. Concrete
`mc-eval` (EV15N46A), `ck-eval` (DM330030), and `ak106` (EV74H48A + EV02G02A)
images configure the documented board pins and wait safely for a host SESSION.
The AK evaluation board actually contains **dsPIC33AK128MC106**; it is compiled
as that exact device and does not provide MC105 hardware evidence. Follow the
[Japanese evaluation guide](EVALUATION_JA.md) for wiring, programming and tests.
No image is flashed by these tools. Physical timing and HIL remain unrun.

The minimal profile exposes **one GPIO, one PWM and one ADC logical resource**,
independently enabled by a board-owned capability mask. GPIO direction, opaque
pin token, safe level, PWM configuration, ADC channel/reference/result width,
and lease duration are fixed by the profile. There is no arbitrary pin, SFR,
reference, routing or clock access from the wire. Native unsupported/error
statuses remain visible.

## Run locally

```sh
python3 tools/verify_normal_port_extender.py
ASAN_OPTIONS=detect_leaks=0 python3 tools/verify_normal_port_extender.py --sanitize
python3 tools/normal_port_extender_frame.py encode hello
python3 tools/normal_port_extender_frame.py encode arm --session 123 --sequence 1
python3 tools/normal_port_extender_frame.py encode gpio-write --session 123 --sequence 2 --arg 1
# With existing repository toolchain/DFP environment variables configured:
python3 tools/build_normal_port_extender.py mc
python3 tools/build_normal_port_extender.py ck
python3 tools/build_normal_port_extender.py ak
python3 tools/build_normal_port_extender.py mc-eval
python3 tools/build_normal_port_extender.py ck-eval
python3 tools/build_normal_port_extender.py ak106
```

The host verifier exercises protocol, transport and register models. Run the
exact vendor build separately for each selected image; inspect its current
`build-evidence.json`, compiler/DFP identity, source and ELF/HEX hashes, board
binding, and session mode. An older build or another image does not close this
candidate's compile gate. The source snapshot contains no prebuilt firmware.
Native-master image verification remains separate.

The Python codec only makes/decodes bytes; it never opens a bus or transmits.
The test profile's GPIO token 42 and peripheral instance numbers are **mock
identifiers**, not proposed board wiring. The sanitizer command disables leak
checking for traced execution environments; address/undefined checks still run.

## Ownership and lifecycle

1. The board image establishes safe reset defaults, exclusive peripheral/pin
   ownership and a real progressing monotonic clock, then binds native time.
2. Construct a reviewed `pe_profile_t` and call `pe_init()` once per ownership
   lifetime, with a **fresh, nonzero 32-bit boot/session epoch**. The board must
   prevent epoch reuse across reboot/reinitialization within the replay horizon
   (for example, an appropriately managed persistent counter). A constant boot
   token is unsuitable. The epoch is freshness/correlation, not authentication.
   The explicit evaluation alternative is `pe_init_host_session()`: boot with
   session zero and safe outputs, then let the exclusive host reserve a new
   persistent token and send SESSION before ARM. The same token cannot rekey a
   live device. This supports clean evaluation restart without target flash
   writes; it **does not reject replay of a captured SESSION + ARM stream across
   reset**, and is not a production cross-reset replay guarantee. Do not attach
   actuators. The supplied host refuses a pre-existing device session and never
   clears its session journal automatically. POSIX syncs the file and new
   containing-directory entries; Windows uses file fsync. Freshness after host
   power/storage loss is not qualified by this evaluation pack.
3. Initialization configures the GPIO with its reviewed safe level, opens the
   selected PWM and ADC through native HAL and explicitly stops PWM. Any native
   failure latches a fault and attempts all known output-safe actions. Failed
   initialization is not permission to ARM.
4. Call `pe_service()` regularly even with no bus traffic. Every call to this
   module and native HAL is externally serialized and task-context only.
5. Before destroying storage or reinitializing, the integration must separately
   establish safe outputs and end native ownership. `pe_init()` is not a live
   reset/teardown operation: it clears its state and is forbidden on an active
   instance. Do not rebind/unbind time while drivers remain open.

A native call may block for its native deadline. The link lease is cooperative,
not an ISR-independent or hardware safety watchdog. Its physical response bound
includes service scheduling and native operation/recovery latency. Software
cannot guarantee a safe pin if its HAL call fails, power is lost or execution
stalls. Real safety-critical use needs an independently reviewed interlock/WDT
and measured worst-case timing.

## SPI service boundary

`pe_spi_transport.[ch]` implements a serialized, owner-task polling transport.
Each exact-target directory contains a real slave register driver, dedicated
image main and an unbound-by-default board provider. Native `mcu_hal_spi_*`
remains the separate synchronous **master** API and is not used as a slave
interface. No SPI ISR/DMA or UART service is implied. MC's SysTick ISR only
advances monotonic time; CK/AK use independently progressing hardware timers.

A separately reviewed **READY output** goes low before owner work/recovery and
high only after the next response has been preloaded. Host must obey READY,
byte-aligned 48-byte transactions, and reviewed SS setup/high gaps and SCK limits.
There are no idle-loop READY pulses. Polling cannot claim capture of arbitrary
sub-byte CS glitches or unbounded SCK. Native safe-output recovery takes priority
if a lease expires while CS is held low; that active frame is discarded.

Each CS transaction clocks exactly **48 bytes in both directions**:

- Before CS begins, the board transport snapshots a prepared reply using
  `pe_spi_snapshot_reply()` into transport-owned stable TX storage
- During CS, it shifts that previous reply and captures 48 request bytes in a
  different, transport-owned RX buffer
- After CS rises and the owner task has the immutable completed frame, call
  `pe_spi_submit_frame()`, then service in normal task context
- The newly prepared reply is available for a **later** transaction, never the
  transaction carrying that request

Snapshot/copy/ISR ownership transfer must be synchronized by the target
transport; these APIs do not provide atomic ISR synchronization. The transmit
snapshot remains immutable throughout CS. Short/long/overrun transfers are
invalid; the integration passes a length other than 48 for a transport error
and must never present a truncated or overflowed buffer as a valid full frame.
A malformed frame cannot change outputs or keep the lease alive. The board must
also define minimum CS-high turnaround, allowed SPI mode/SCK, MISO tri-state,
slave selection/recovery, buffering and backpressure before hardware use. A
single mailbox is not evidence that back-to-back hardware transactions work.

The initial prepared reply after successful initialization also contains valid
HELLO discovery. No zero-filled reply can masquerade as a ready device.

Host flow: HELLO (discover fresh session), read/poll its later reply, ARM with
sequence 1, correlate the later reply, then request operation sequence 2.
Use STATUS to retrieve the latest accepted command's current result. Sending
STATUS cannot execute or acknowledge receipt of a pending command by itself;
`pe_service()` is the executor. Only one accepted command is held at a time.

## Wire v1

All multibyte integers are little-endian. Both directions have a CRC-32/ISO-HDLC
at byte 44, over bytes 0..43: reflected polynomial `0xedb88320`, initial and final
XOR `0xffffffff`. Standard check vector `123456789` is `0xcbf43926`. Encoding is
byte-wise, never compiler packing or host-ABI dependent.

### Request, 48 bytes

| Offset | Bytes | Meaning |
|---|---:|---|
| 0 | 2 | ASCII `PE` |
| 2 | 1 | Version 1 |
| 3 | 1 | Opcode |
| 4 | 4 | Reserved, zero |
| 8 | 4 | Session |
| 12 | 4 | Sequence |
| 16 | 4 | Argument |
| 20 | 24 | Reserved, zero |
| 44 | 4 | CRC |

| Opcode | Name | Argument / behavior |
|---:|---|---|
| 0 | HELLO | Session/sequence/argument all zero; discovery only |
| 1 | STATUS | Current session, sequence/argument zero; latest command result |
| 2 | ARM | Zero; safe outputs first, then enable writes/starts |
| 3 | DISARM | Zero; attempt all output-safe actions |
| 4 | KEEPALIVE | Zero; explicit lease renewal while armed |
| 5 | GPIO_WRITE | 0 or 1; only profile-selected output GPIO |
| 6 | GPIO_READ | Zero; read profile-selected GPIO |
| 7 | PWM_DUTY | 0..1,000,000 ppm; return native actual values |
| 8 | PWM_START | Zero |
| 9 | PWM_STOP | Zero; allowed while disarmed |
| 10 | ADC_READ | Zero; one native synchronous conversion |
| 11 | SESSION | Evaluation mode only: proposed nonzero session, sequence/argument zero; adopt once per boot without arming |

Non-query commands use exactly `last_accepted + 1`, starting at 1. Rejected
requests do not consume sequence numbers. Numbers never wrap: at UINT32_MAX,
outputs still expire normally, and a fresh board-managed session is required
before further commands. HELLO/STATUS/SESSION do not consume sequence numbers.
SESSION retry is idempotent only before the first ordinary command is accepted;
all later SESSION requests are rejected and cannot reset sequence state.

### Reply, 48 bytes

| Offset | Bytes | Meaning |
|---|---:|---|
| 0 | 2 | ASCII `PR` |
| 2 | 1 | Version 1 |
| 3 | 1 | Command opcode (STATUS returns the original command opcode) |
| 4 | 1 | Command/protocol status |
| 5 | 1 | Phase: 0 idle, 1 accepted, 2 applied, 3 failed |
| 6 | 1 | Bit0 armed, bit1 fault-latched, bit2 HAL-safe-confirmed, bit3 needs host SESSION |
| 7 | 1 | Current service health, separate from historical command status |
| 8 | 4 | Current session |
| 12 | 4 | Result sequence |
| 16 | 4 | Last accepted sequence |
| 20 | 4 | Last successfully applied sequence |
| 24 | 16 | Four uint32 result words |
| 40 | 4 | Native status as signed int32 |
| 44 | 4 | CRC |

Status values: 0 OK, 1 bad frame, 2 bad session, 3 busy, 4 bad sequence,
5 not armed, 6 unsupported, 7 range, 8 HAL error, 9 expired, 10 faulted,
11 not initialized. Framing rejection uses opcode/sequence zero when they
cannot be trusted. Protocol rejection is transient; it does not erase the
cached accepted command or its result. HELLO's phase is idle and result words
are capability mask (GPIO=1, PWM=2, ADC=4), lease ticks, tick resolution in
microseconds, and ADC full-scale code (zero if ADC disabled). Capabilities
identify the selected board profile; also inspect initialization health/fault.

APPLIED payloads:

- GPIO_READ: word0 level (0/1)
- PWM_DUTY: actual frequency Hz, actual duty ppm, period ticks, compare ticks
- ADC_READ: raw code, full-scale code, selected reference microvolts, converted
  microvolts. A raw code beyond the configured width fails closed
- Others: all zero

`APPLIED` means the synchronous native operation returned success, not waveform
measurement, simultaneous GPIO/PWM update, peripheral rollback, a PWM latch
edge timestamp, or physical safety certification. Commands are sequential.
A failed command may have caused partial hardware effects before safe recovery.

## Retry, completion and safety rules

- ACCEPTED means validated and queued; outputs/ADC work have not yet run
- An identical retry of the **latest accepted** frame returns its current cached
  result and never reapplies it. The full frame must match, not just sequence
- Changing a frame under the same sequence, older/out-of-order sequences and
  stale sessions are rejected. Only one result is retained: the host must not
  advance until it has dealt with the prior outcome
- Reply loss is handled by retrying the identical frame. A rejected newer frame
  while busy is retried with the same not-yet-consumed next sequence
- HELLO, STATUS, malformed/stale traffic, acceptance and duplicate retries never
  renew the lease. **Only successfully applied ARM/KEEPALIVE renew it**. Regular
  GPIO/ADC traffic is not a substitute for an explicit keepalive
- At lease expiry, GPIO returns to its board-reviewed safe level and PWM stops
  in its configured safe state. A pending command becomes FAILED/expired without
  execution. An already completed result remains immutable; health=expired and
  armed=false report current state independently
- ARM/KEEPALIVE cannot erase an old deadline by renewing after it expired during
  synchronous work. Timing uses unsigned subtraction and leases are nonzero,
  at most 0x7fffffff ticks. The integration must service within this observation
  horizon so multiple tick wraps cannot hide elapsed time
- ARM always starts from safe outputs; it never restores a stale GPIO output or
  starts PWM. PWM duty remains the last configured value until changed
- Any native operation failure latches a fault and attempts every owned output's
  safe action even if another fails. DISARM can retry those actions; it does not
  clear the fault. No in-band fault-clear/reinitialize command is provided
- HAL-safe-confirmed only means every required native safe action acknowledged
  success. If an action fails, that flag is false and fault is latched. Safe-level
  polarity and stop mode remain reviewed board policy
- CRC and sequence/session checks detect corruption/retry mistakes. They do not
  authenticate hosts or protect against a malicious bus peer

## Exact target implementations

- [MC image notes](../../targets/pic32cm1216mc00048/mc_normal_extender.md):
  SERCOM0 SPI client, reviewed four-pad mapping and READY, 4-MHz reset clock plus
  1-ms SysTick, existing GPIO/PWM/ADC leaf reuse through a separate image
- [CK image notes](../../targets/dspic33ck256mp508/ck_normal_extender.md):
  SPI1 enhanced slave/PPS, separately reviewed READY, CCP9 32-bit microsecond
  timebase, native GPIO/PWM/ADC composition and image-local PWM clock selection
- [AK image notes](../../targets/dspic33ak128mc105/ak_normal_extender.md):
  exact **128MC105**, SPI1 enhanced slave/PPS, Timer1 monotonic time,
  image-local GPIO/SCCP PWM/ADC implementation with explicit clock ownership

The build tool explicitly excludes each target's original master main/platform
composition as appropriate. MC reuses original GPIO/PWM leaf functions without
calling its master initializer; CK replaces its platform at link time; AK has a
separate native composition because the original image lacks generic GPIO/PWM.

Each board descriptor constrains actual package-level routing, resource
conflicts, READY and profile semantics. None selects a guessed connector. Generic
bindings require a board-owned durable, nonzero, never-reused boot epoch before
enabling transport. The three concrete evaluation bindings use the explicit
host-session mode described above. The source defaults do not write NVM or
manufacture an epoch.

## Remaining integration and hardware gates

1. Select and review a real board descriptor for each desired image: connector
   locators, supply/loads, SS/SCK/MOSI/MISO/READY, GPIO safe level, PWM safe state,
   ADC reference, exclusive clocks/peripherals and boot/reset policy
2. Select the documented evaluation host-session policy or provide a reviewed
   durable epoch implementation; integrate the host with READY and the
   byte-framed protocol
3. Run the exact vendor compile/link command against that reviewed descriptor,
   retain source/firmware hashes, and review the resulting build evidence. The
   default-unbound compile proves source/link compatibility only
4. Only under separate flash/HIL authorization, test physical GPIO/PWM safe
   waveforms, ADC reference/code accuracy, MISO tri-state, CS short/long/glitch,
   back-to-back pacing, resets, stale-session rejection, lost replies, overrun,
   clock faults and lease expiry under maximum polling/native workload
5. Measure scheduling/SCK/READY/SS bounds and independent interlock requirements
   before deployment. No measured maximum SCK or safety certification is claimed

## Evidence boundary

Included tests cover wire/CRC golden vectors, capability discovery, distinct
acceptance/application, GPIO/PWM/ADC calls, malformed/short/long frames, payload
validation, BUSY, replay conflict, stale session, sequence exhaustion, lease
expiry and wrap, unchanged historical result, renewal across a deadline,
unsupported/failed native calls, safe-output failure and 10,000 noise frames.
Mock time/register/peripheral behavior is limited evidence. Additional shared
transport tests cover FIFO preload, stable previous replies, READY transitions,
short/long/unobserved CS, overflow recovery, final-byte draining and held-CS
lease expiry. Three exact-register driver models test each separate composition.

Exact slave compile/link is reported by the dedicated per-target build evidence,
never inferred from existing HAL workflow success. Physical SPI electrical
behavior, IRQ/DMA timing, safe-output waveforms and HIL remain **NOT_RUN**.

## Touch services in Peripheral Fabric

The same 48-byte service now exposes coherent Touch capabilities and snapshots.
Buttons, sliders and wheels report validity, calibration, faults and generation;
stale input is not reported as a valid release. Touch reads do not arm outputs or
renew their output lease. See the [Touch protocol](touch/PROTOCOL.md).

- [CK / AK native Touch and MTCH2120 evaluation](touch/EVALUATION_JA.md)
- [Independent MTCH2120 driver](touch/MTCH2120.md)
- [External vendor inputs and licenses](touch/NOTICE_MICROCHIP_TOUCH_JA.md)

These are experimental source profiles. Native CK/AK acquisition uses separately
obtained Microchip Touch 4.4.0; its binaries, headers and templates are not bundled.
The public three-board GPIO/PWM/ADC evaluation pack remains separate. Touch builds
are local outputs; exact vendor execution, sensing and physical HIL need their
own evidence. MC105/MC106 and PIC32CM profiles do not gain native Touch support.
