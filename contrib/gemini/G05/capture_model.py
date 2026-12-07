# SPDX-License-Identifier: Apache-2.0
"""Host-side capture / logic analyzer reference model for OpenPeripheralCore (G05).

Models include/mcu_hal/ (GPIO/SPI/I2C/PWM/time) logical signal capture on a host
with pre/post-triggering, ring-buffer wrap-around, missing samples, and overflow.

DISCLAIMER: This is a host-side functional reference model only. It makes NO
claims regarding real hardware DMA bandwidth, sampling rate, or pin timing.
"""

from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum
from typing import List, Optional, Sequence, Tuple

NO_HW_PERF_DISCLAIMER = (
    "Host-side reference model only; no real hardware bandwidth, DMA throughput, "
    "or hardware sampling performance is claimed or verified."
)

VALID_DOMAINS = frozenset({"gpio", "spi", "i2c", "pwm", "time"})
VALID_TRIGGER_MODES = frozenset(
    {"none", "rising", "falling", "either", "mask", "edge_and_mask"}
)
TICK_MODULO = 1 << 32


class McuHalStatus(IntEnum):
    """Mirrors include/mcu_hal/status.h."""

    OK = 0
    EINVAL = -1
    EBUSY = -2
    ETIMEOUT = -3
    EIO = -4
    ENACK = -5
    ECOLLISION = -6
    ENOTSUP = -7
    ESTATE = -8
    ERANGE = -9


class CaptureError(ValueError):
    """Error carrying an mcu_hal_status_t-compatible code."""

    def __init__(self, status: McuHalStatus, message: str) -> None:
        super().__init__(f"[{status.name} ({int(status)})] {message}")
        self.status = status
        self.detail = message


@dataclass(frozen=True)
class TimeBase:
    """Mirrors include/mcu_hal/time.h (uint32_t mcu_hal_tick_t + resolution_us)."""

    resolution_us: int = 1
    tick_bits: int = 32

    def __post_init__(self) -> None:
        if self.resolution_us <= 0:
            raise CaptureError(McuHalStatus.EINVAL, "resolution_us must be > 0")
        if self.tick_bits <= 0 or self.tick_bits > 64:
            raise CaptureError(McuHalStatus.ERANGE, "tick_bits must be in 1..64")

    @property
    def tick_mask(self) -> int:
        return (1 << self.tick_bits) - 1

    def elapsed(self, now: int, then: int) -> int:
        return (now - then) & self.tick_mask


@dataclass(frozen=True)
class ChannelSpec:
    """Logical capture channel mapped to an include/mcu_hal/ peripheral."""

    name: str
    domain: str = "gpio"
    pin_token: Optional[int] = None  # opaque uint16_t mcu_hal_gpio_t

    def __post_init__(self) -> None:
        if not self.name or any(c.isspace() for c in self.name):
            raise CaptureError(McuHalStatus.EINVAL, f"invalid channel name: {self.name!r}")
        if self.domain not in VALID_DOMAINS:
            raise CaptureError(McuHalStatus.EINVAL, f"unsupported domain: {self.domain!r}")
        if self.pin_token is not None and not (0 <= self.pin_token <= 0xFFFF):
            raise CaptureError(
                McuHalStatus.ERANGE, f"pin_token out of uint16 range: {self.pin_token}"
            )


@dataclass(frozen=True)
class TriggerConfig:
    """Trigger specification supporting edge, mask, and combined modes."""

    mode: str = "none"
    channel: Optional[int] = None
    mask: int = 0
    match: int = 0
    pre_trigger_samples: int = 0
    post_trigger_samples: int = 0


@dataclass(frozen=True)
class Sample:
    """Single captured or missing sample slot."""

    seq: int
    tick: int
    values: Optional[int]
    missing: bool = False


@dataclass(frozen=True)
class CaptureSummary:
    """Immutable snapshot of a capture session."""

    channels: Tuple[ChannelSpec, ...]
    timebase: TimeBase
    samples: Tuple[Sample, ...]
    triggered: bool
    trigger_seq: Optional[int]
    trigger_tick: Optional[int]
    total_ingested: int
    wrap_count: int
    missing_count: int
    overflow: bool
    overflow_lost_count: int
    state: str
    disclaimer: str = NO_HW_PERF_DISCLAIMER


class RingBuffer:
    """Fixed-capacity ring buffer with explicit wrap-around accounting."""

    def __init__(self, capacity: int) -> None:
        if capacity <= 0:
            raise CaptureError(McuHalStatus.EINVAL, "buffer_capacity must be > 0")
        self._capacity = capacity
        self._slots: List[Optional[Sample]] = [None] * capacity
        self._head = 0
        self._count = 0
        self._wrap_count = 0

    @property
    def capacity(self) -> int:
        return self._capacity

    @property
    def count(self) -> int:
        return self._count

    @property
    def is_full(self) -> bool:
        return self._count == self._capacity

    @property
    def wrap_count(self) -> int:
        return self._wrap_count

    def push_overwrite(self, item: Sample) -> bool:
        """Append item, overwriting oldest entry on wrap-around. Returns True if wrapped."""
        wrapped = False
        if self._count < self._capacity:
            idx = (self._head + self._count) % self._capacity
            self._slots[idx] = item
            self._count += 1
        else:
            self._slots[self._head] = item
            self._head = (self._head + 1) % self._capacity
            self._wrap_count += 1
            wrapped = True
        return wrapped

    def push_strict(self, item: Sample) -> bool:
        """Append item only if space remains. Returns False on overflow."""
        if self._count >= self._capacity:
            return False
        idx = (self._head + self._count) % self._capacity
        self._slots[idx] = item
        self._count += 1
        return True

    def trim_oldest_to(self, keep: int) -> None:
        """Drop oldest entries so at most `keep` newest entries remain."""
        if keep < 0:
            raise CaptureError(McuHalStatus.EINVAL, "keep must be >= 0")
        if self._count > keep:
            drop = self._count - keep
            for _ in range(drop):
                self._slots[self._head] = None
                self._head = (self._head + 1) % self._capacity
                self._count -= 1

    def to_tuple(self) -> Tuple[Sample, ...]:
        out: List[Sample] = []
        for i in range(self._count):
            slot = self._slots[(self._head + i) % self._capacity]
            assert slot is not None
            out.append(slot)
        return tuple(out)


class LogicAnalyzer:
    """Host-side logic analyzer reference model."""

    def __init__(
        self,
        channels: Sequence[ChannelSpec],
        buffer_capacity: int,
        trigger: Optional[TriggerConfig] = None,
        timebase: Optional[TimeBase] = None,
    ) -> None:
        if not channels:
            raise CaptureError(McuHalStatus.EINVAL, "at least one channel is required")
        names = [c.name for c in channels]
        if len(set(names)) != len(names):
            raise CaptureError(McuHalStatus.EINVAL, "duplicate channel names are not allowed")
        if buffer_capacity <= 0:
            raise CaptureError(McuHalStatus.EINVAL, "buffer_capacity must be > 0")

        self._channels = tuple(channels)
        self._timebase = timebase or TimeBase()
        self._trigger = trigger or TriggerConfig()
        self._value_mask = (1 << len(self._channels)) - 1
        self._validate_trigger(self._trigger, buffer_capacity)

        self._ring = RingBuffer(buffer_capacity)
        self._state = "ARMED"
        self._seq = 0
        self._prev_valid_values: Optional[int] = None
        self._prev_was_missing = False
        self._triggered = False
        self._trigger_seq: Optional[int] = None
        self._trigger_tick: Optional[int] = None
        self._post_remaining = self._trigger.post_trigger_samples
        self._missing_count = 0
        self._overflow = False
        self._overflow_lost_count = 0

    def _validate_trigger(self, trig: TriggerConfig, capacity: int) -> None:
        if trig.mode not in VALID_TRIGGER_MODES:
            raise CaptureError(McuHalStatus.EINVAL, f"invalid trigger mode: {trig.mode!r}")
        if trig.pre_trigger_samples < 0 or trig.post_trigger_samples < 0:
            raise CaptureError(
                McuHalStatus.EINVAL, "pre_trigger_samples and post_trigger_samples must be >= 0"
            )
        if trig.pre_trigger_samples >= capacity:
            raise CaptureError(
                McuHalStatus.ERANGE,
                f"pre_trigger_samples ({trig.pre_trigger_samples}) must be < buffer_capacity ({capacity})",
            )

        needs_edge = trig.mode in {"rising", "falling", "either", "edge_and_mask"}
        needs_mask = trig.mode in {"mask", "edge_and_mask"}

        if needs_edge:
            if trig.channel is None or not (0 <= trig.channel < len(self._channels)):
                raise CaptureError(
                    McuHalStatus.EINVAL, f"invalid trigger channel: {trig.channel!r}"
                )
        elif trig.channel is not None:
            raise CaptureError(
                McuHalStatus.EINVAL, f"trigger channel not applicable for mode {trig.mode!r}"
            )

        if trig.mask < 0 or trig.match < 0:
            raise CaptureError(McuHalStatus.EINVAL, "trigger mask and match must be >= 0")
        if (trig.mask & ~self._value_mask) != 0 or (trig.match & ~self._value_mask) != 0:
            raise CaptureError(
                McuHalStatus.ERANGE, "trigger mask/match exceeds configured channel width"
            )
        if needs_mask and trig.mask == 0:
            raise CaptureError(McuHalStatus.EINVAL, f"mode {trig.mode!r} requires non-zero mask")
        if not needs_mask and (trig.mask != 0 or trig.match != 0):
            raise CaptureError(
                McuHalStatus.EINVAL, f"mask/match not applicable for mode {trig.mode!r}"
            )

    def _matches_trigger(self, values: Optional[int], missing: bool) -> bool:
        mode = self._trigger.mode
        if mode == "none":
            return True
        if missing or values is None:
            return False

        edge_ok = True
        if mode in {"rising", "falling", "either", "edge_and_mask"}:
            if self._prev_was_missing or self._prev_valid_values is None:
                return False
            assert self._trigger.channel is not None
            bit = 1 << self._trigger.channel
            prev_bit = bool(self._prev_valid_values & bit)
            curr_bit = bool(values & bit)
            if mode == "rising" or mode == "edge_and_mask":
                edge_ok = (not prev_bit) and curr_bit
            elif mode == "falling":
                edge_ok = prev_bit and (not curr_bit)
            elif mode == "either":
                edge_ok = prev_bit != curr_bit

        mask_ok = True
        if mode in {"mask", "edge_and_mask"}:
            mask_ok = (values & self._trigger.mask) == (self._trigger.match & self._trigger.mask)

        return edge_ok and mask_ok

    def push_sample(self, tick: int, values: Optional[int], missing: bool = False) -> McuHalStatus:
        """Ingest one sample (or missing-sample marker) at `tick`."""
        if self._state == "COMPLETE":
            raise CaptureError(McuHalStatus.ESTATE, "capture is already COMPLETE")
        if tick < 0 or tick > self._timebase.tick_mask:
            raise CaptureError(McuHalStatus.ERANGE, f"tick out of range: {tick}")
        if missing:
            if values is not None:
                raise CaptureError(McuHalStatus.EINVAL, "missing sample must have values=None")
            self._missing_count += 1
        else:
            if values is None or values < 0 or (values & ~self._value_mask) != 0:
                raise CaptureError(McuHalStatus.ERANGE, f"sample values out of range: {values!r}")

        sample = Sample(seq=self._seq, tick=tick, values=values, missing=missing)
        self._seq += 1

        if self._state == "ARMED":
            fired = self._matches_trigger(values, missing)
            if fired:
                # Retain at most pre_trigger_samples before the trigger sample.
                self._ring.trim_oldest_to(self._trigger.pre_trigger_samples)
                ok = self._ring.push_strict(sample)
                assert ok  # guaranteed because pre_trigger_samples < capacity
                self._triggered = True
                self._trigger_seq = sample.seq
                self._trigger_tick = sample.tick
                if self._post_remaining == 0:
                    self._state = "COMPLETE"
                else:
                    self._state = "POST_TRIGGER"
            else:
                self._ring.push_overwrite(sample)
        elif self._state == "POST_TRIGGER":
            if not self._ring.push_strict(sample):
                self._overflow = True
                self._overflow_lost_count += 1
            self._post_remaining -= 1
            if self._post_remaining == 0:
                self._state = "COMPLETE"

        if missing:
            self._prev_was_missing = True
        else:
            self._prev_valid_values = values
            self._prev_was_missing = False

        return McuHalStatus.OK

    def record_missing(self, tick: int) -> McuHalStatus:
        """Convenience wrapper to record a dropped/missing sample at `tick`."""
        return self.push_sample(tick=tick, values=None, missing=True)

    def record_overflow(self, lost_samples: int) -> McuHalStatus:
        """Record an explicit upstream/DMA buffer overrun event."""
        if lost_samples <= 0:
            raise CaptureError(McuHalStatus.EINVAL, "lost_samples must be > 0")
        self._overflow = True
        self._overflow_lost_count += lost_samples
        return McuHalStatus.OK

    def snapshot(self) -> CaptureSummary:
        """Return an immutable snapshot of the current capture state."""
        return CaptureSummary(
            channels=self._channels,
            timebase=self._timebase,
            samples=self._ring.to_tuple(),
            triggered=self._triggered,
            trigger_seq=self._trigger_seq,
            trigger_tick=self._trigger_tick,
            total_ingested=self._seq,
            wrap_count=self._ring.wrap_count,
            missing_count=self._missing_count,
            overflow=self._overflow,
            overflow_lost_count=self._overflow_lost_count,
            state=self._state,
        )
