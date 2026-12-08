# Experimental Touch extension to normal Port Extender v1

The 48-byte request/reply framing, CRC-32, session, accepted/applied sequence,
previous-transaction reply and immutable latest-request retry rules remain in
[the normal protocol](../README.md). All new requests use a nonzero active
session and the next command sequence. Touch reads never ARM an output or renew
its lease. `STATUS` still retrieves the last command result; it is not a new
measurement request.

HELLO capability bit `0x00000008` means a real Touch provider is configured and
linked into this image. It does not assert completed calibration, a connected
external IC, a healthy acquisition or physical qualification. Each command
reports its own result. Images without the provider reject all new operations.

## Commands and four reply data words

| Opcode | Name | Request argument | Reply data[0..3] on success |
|---:|---|---|---|
| 12 | TOUCH_CAPS | 0 | features, sensor_mask, button_mask, scroller_count |
| 12 | TOUCH_CAPS | 1..scroller_count | scroller_index (=arg−1), kind, sensor_mask, position_bits |
| 13 | TOUCH_SAMPLE | 0 | generation, buttons, valid_sensors, published_at_ticks |
| 14 | TOUCH_MASKS | 0 | generation, valid_sensors, calibrating_sensors, fault_sensors |
| 15 | TOUCH_SCROLLER | 0..scroller_count−1 | generation, scroller_index, flags, position |
| 16 | TOUCH_RAW | sensor ID 0..31 | generation, sensor_id, signal, reference |

All values are unsigned little-endian 32-bit words in the existing reply data
slots. Reserved request bytes remain zero. Unused arguments, unavailable
indices and unsupported kinds fail before acceptance. No wire request writes
vendor configuration, changes a pin assignment or takes acquisition resources.
MTCH runtime tuning is a separate driver API; it is not exposed by these reads.

Features: bit0 independent buttons, bit1 slider, bit2 wheel, bit3 coherent raw
signal/reference. Kind1 is slider and kind2 is wheel. Up to32 configured logical
sensor IDs and four scrollers fit this experimental contract; these are software
limits, not claims about every MCU. The current native board images configure
2, 5 or8 sensors and 0, 1 or2 scrollers. Sensor masks are logical channels, not
physical ADC/CVD channel numbers. Independent buttons and scroller electrodes
have disjoint masks.

Scroller flags: bit0 valid, bit1 detected; other bits are zero. A position is
usable only when both flags are set. Inactive or invalid positions are zero.
Position is 0..(2^position_bits−1), with1..16 position bits. Current boards use
8 bits. Wheel wrap is part of the wheel coordinate, not a cumulative turn count.

`valid_sensors`, `calibrating_sensors`, `fault_sensors` are subsets of the
configured sensor mask. Valid sensors cannot also be calibrating/faulted.
`buttons` is a subset of both button_mask and valid_sensors. A zero button bit
whose validity bit is zero must not be interpreted as an observed release.
An acquisition may publish a current calibration/invalidity observation with
no valid measurements. This is distinct from an absent/stale snapshot.

## Coherence, time and retry

TOUCH_SAMPLE atomically copies the current complete provider snapshot into a
service-owned latch. Its successful result includes the generation and device
publication tick. TOUCH_MASKS/SCROLLER/RAW then inspect that **same latch**, even
if background acquisition has published a newer live sample. Every detail
reply carries the latched generation so the host can reject mixed groups.
Another successfully applied TOUCH_SAMPLE replaces the latch. A failed SAMPLE
invalidates it, and detail requests fail until the next successful SAMPLE.

Detail requests intentionally return historical latched data. They neither
refresh its timestamp nor imply the finger is still at that position. There is
no event FIFO, edge history or guarantee of observing taps between host reads.
The bundled host records the time needed to retrieve a group, checks all
returned generations and masks, and uses `None` for inactive/invalid positions.

Generation wraps modulo2^32. Equality identifies a group; arithmetic ordering
across wrap is not a supported freshness test. Publication time uses HELLO's
native tick resolution and represents foreground publication, not the exact
physical sensing instant. The provider's configured maximum age is enforced
before a new latch is returned. A stalled acquisition is invalidated permanently
when its age expires during service, so a later clock wrap cannot resurrect it.
Service/time observations must remain within the native half-counter interval.

Retries of the exact latest request return its original accepted/applied or
failed command outcome. A retried SAMPLE does not capture a newer frame. A
later read must use a new sequence. A TOUCH read accepted then failing consumes
its accepted sequence but does not advance applied_sequence.

## Errors and ownership

- `PE_BUSY` (3), phaseFAILED: no first snapshot/latch, or requested raw sensor
  currently invalid; use a new sequence to ask again later
- `PE_TOUCH_STALE` (12), phaseFAILED: no fresh live sample within its maximum age
- `PE_HAL_ERROR` (8), phaseFAILED: provider/clock/bus failure; signed hal_status
  retains native NACK, collision, timeout, state or I/O distinctions
- `PE_UNSUPPORTED` (6): no provider or no requested raw/scroller capability
- `PE_RANGE` (7): invalid page/index/argument

Touch errors do not silently become valid releases and do not by themselves
change unrelated outputs. Clock/timebase failure is different: an exact-target
terminal guard must stop transport and force owned outputs safe if the lease
clock becomes unusable. Lease checks run around bounded input progression as
well as ordinary commands.

Background Touch service runs after draining/preloading SPI on every transport
poll, including idle and CS-low periods. Each step, including vendor foreground
processing and interrupts, must fit the board's polling budget. Current500µs
budgets and1kHz SPI profiles are bench starting constraints; HIL must establish
the actual worst-case durations.

MTCH2120 advertises buttons only through this coherent interface. Its raw and
reference banks require separate I²C reads with no documented scan latch, so
those diagnostic arrays are not advertised as coherent RAW or used to pretend
that the IC natively produces slider/wheel positions.
