"""Analytical port-extender screening; caller assumptions, no hardware backend.

Each core is screened independently. Necessary resource/serialization bounds
are never a schedulability, real-time, E2E-latency or device-capability proof.
"""

from dataclasses import dataclass
from fractions import Fraction
from typing import Mapping
def rational(value) -> Fraction:
    """Require exact input: JSON strings/integers, not silently rounded floats."""
    if type(value) not in (str, int, Fraction):
        raise ValueError("coefficients and bounds must be exact strings, integers or Fractions")
    try:
        return Fraction(value)
    except (ValueError, ZeroDivisionError) as error:
        raise ValueError("invalid finite rational") from error


def _integer(value, name, minimum=0):
    if type(value) is not int or value < minimum:
        raise ValueError(f"{name} must be an integer >= {minimum}")
    return value


def _positive(value, name):
    value = rational(value)
    if value <= 0:
        raise ValueError(f"{name} must be positive")
    return value


def core_budget(clock_hz, release_rate_hz, *, target_wcet_cycles=None,
                reserved_cycles_per_period=None, core_available=None):
    """One serial deadline on ONE core; never multiply this budget by core count."""
    clock = _integer(clock_hz, "clock_hz", 1)
    rate = _positive(release_rate_hz, "release_rate_hz")
    if core_available is not None and type(core_available) is not bool:
        raise ValueError("core_available must be bool or None")
    cycles = Fraction(clock) / rate
    missing = []
    known = 0
    for name, value in (("target_wcet_cycles", target_wcet_cycles),
                        ("reserved_cycles_per_period", reserved_cycles_per_period)):
        if value is None:
            missing.append(name)
        else:
            known += _integer(value, name)
    if core_available is None:
        missing.append("core_available")
    status = ("INFEASIBLE" if core_available is False or known > cycles else
              "UNKNOWN" if missing else "NECESSARY_BOUNDS_FIT")
    return {"scope": "ONE_CORE_ANALYTICAL", "clock_hz": clock,
            "release_rate_hz": str(rate), "cycles_per_period": str(cycles),
            "period_us": str(Fraction(1_000_000) / rate), "status": status,
            "core_available": core_available, "missing": missing,
            "declared_target_wcet_cycles": target_wcet_cycles,
            "reserved_cycles_per_period": reserved_cycles_per_period,
            "utilization": None if missing else str(Fraction(known) / cycles),
            "schedulability_proved": False, "hardware_fpu_assumed": False}


def ram_budget(allocations: Mapping[str, int], *, capacity_bytes, reserved_bytes=None):
    """Single aggregate capacity; physical bank/core accessibility is unverified.

    Reserve must explicitly include excluded users. A total-byte fit does not
    establish that any particular allocation fits an accessible physical bank.
    """
    capacity = _integer(capacity_bytes, "capacity_bytes", 1)
    if not isinstance(allocations, Mapping) or any(type(k) is not str or not k for k in allocations):
        raise ValueError("allocations must map nonempty names to byte counts")
    total = sum(_integer(v, "allocation bytes") for v in allocations.values())
    reserve = 0 if reserved_bytes is None else _integer(reserved_bytes, "reserved_bytes")
    status = ("INFEASIBLE" if total + reserve > capacity else
              "UNKNOWN" if reserved_bytes is None else "NECESSARY_BOUNDS_FIT")
    return {"scope": "TOTAL_RAM_ANALYTICAL", "capacity_bytes": capacity,
            "capacity_assumption": "Single aggregate capacity; physical bank/core accessibility unverified",
            "allocations": dict(allocations), "allocation_bytes": total,
            "reserved_bytes": reserved_bytes, "status": status,
            "remaining_bytes": None if reserved_bytes is None else capacity - total - reserve,
            "missing": ["reserved_bytes"] if reserved_bytes is None else [],
            "linker_or_target_ram_verified": False,
            "bank_and_core_accessibility_verified": False}


def periodic_count(duration_s, rate_hz, phase_s):
    """Count events phase+k/rate (k>=0) in [0,duration), using exact rationals."""
    duration, rate = rational(duration_s), _positive(rate_hz, "rate_hz")
    phase = rational(phase_s)
    if duration < 0 or phase < 0:
        raise ValueError("duration and first-event phase must be nonnegative")
    n = (duration - phase) * rate
    return 0 if n <= 0 else (n.numerator + n.denominator - 1) // n.denominator


def collection_delay_us(sample_rate_hz, block_samples):
    """Maximum earliest-sample collection wait, excluding computation and I/O."""
    rate = _positive(sample_rate_hz, "sample_rate_hz")
    block = _integer(block_samples, "block_samples", 1)
    return Fraction((block - 1) * 1_000_000) / rate


@dataclass(frozen=True)
class TrafficFlow:
    """Complete Ethernet payload, not bare SPI bytes or a full-duplex transfer.

    The caller supplies any IP/UDP/application framing inside that payload.
    This class makes no inference about a peripheral protocol's round trips.
    """

    name: str
    ethernet_payload_bytes: int
    rate_hz: Fraction
    node_count: int = 1
    frames_per_event: int = 1
    phase_s: Fraction | None = None

    def __post_init__(self):
        if type(self.name) is not str or not self.name:
            raise ValueError("flow name must be nonempty")
        payload = _integer(self.ethernet_payload_bytes, "ethernet_payload_bytes")
        if payload > 1500:
            raise ValueError("unfragmented Ethernet payload must be <= 1500 bytes")
        _integer(self.node_count, "node_count", 1)
        _integer(self.frames_per_event, "frames_per_event", 1)
        object.__setattr__(self, "rate_hz", _positive(self.rate_hz, "rate_hz"))
        if self.phase_s is not None:
            phase = rational(self.phase_s)
            if phase < 0:
                raise ValueError("first-event phase must be nonnegative")
            object.__setattr__(self, "phase_s", phase)

    @property
    def wire_bytes_per_frame(self):
        # Untagged frame: 14-byte MAC header + payload + 4-byte FCS, padded to 64.
        # Add 8-byte preamble/SFD and 12-byte IFG as wire-time equivalent bytes.
        return max(64, 18 + self.ethernet_payload_bytes) + 8 + 12


def wire_budget(flows, duration_s, *, bit_rate=10_000_000):
    """Separate sustained-rate and finite-window serialization screens.

    Payload includes any IP/UDP/application header inside the Ethernet frame.
    Node counts mean repeated unicasts; a broadcast is one frame, not N.
    No VLAN, PLCA/turnaround, contention, retries or synchronization is modeled.

    Sustained rates assume each flow continues indefinitely at its declared
    rate. Initial phases do not affect that long-run average. Window accounting
    instead counts releases in [0,duration) and charges every counted frame's
    whole wire cost, including its trailing IFG, to this duration-sized budget.
    A window overcommit need not be a sustained overload: actual completion may
    extend beyond the window when the application's deadlines permit it.
    Neither screen proves per-message deadlines or a feasible schedule.
    """
    duration = _positive(duration_s, "duration_s")
    rate = _integer(bit_rate, "bit_rate", 1)
    rows, known_bytes, missing = [], 0, []
    sustained_bits_per_second = Fraction(0)
    for flow in flows:
        if not isinstance(flow, TrafficFlow):
            raise ValueError("flows must contain TrafficFlow objects")
        events = None if flow.phase_s is None else periodic_count(duration, flow.rate_hz, flow.phase_s)
        frames = None if events is None else events * flow.node_count * flow.frames_per_event
        size = None if frames is None else frames * flow.wire_bytes_per_frame
        flow_bits_per_second = (flow.rate_hz * flow.node_count * flow.frames_per_event
                                * flow.wire_bytes_per_frame * 8)
        sustained_bits_per_second += flow_bits_per_second
        if size is None:
            missing.append(flow.name + ".phase_s")
        else:
            known_bytes += size
        rows.append({"name": flow.name, "ethernet_payload_bytes": flow.ethernet_payload_bytes,
                     "rate_hz": str(flow.rate_hz), "node_count": flow.node_count,
                     "frames_per_event": flow.frames_per_event,
                     "phase_s": None if flow.phase_s is None else str(flow.phase_s),
                     "events_per_node": events, "frames": frames,
                     "wire_bytes_per_frame": flow.wire_bytes_per_frame, "wire_bytes": size,
                     "sustained_bits_per_second": str(flow_bits_per_second)})
    occupancy = Fraction(8 * known_bytes, rate) / duration
    window_status = ("INFEASIBLE" if occupancy > 1 else
                     "UNKNOWN" if missing else "NECESSARY_BOUNDS_FIT")
    sustained_utilization = sustained_bits_per_second / rate
    sustained_status = ("INFEASIBLE" if sustained_utilization > 1 else
                        "NECESSARY_BOUNDS_FIT")
    return {"scope": "ETHERNET_SERIALIZATION_ANALYTICAL", "bit_rate": rate,
            "duration_s": str(duration), "flows": rows,
            "sustained_bits_per_second": str(sustained_bits_per_second),
            "sustained_utilization": str(sustained_utilization),
            "sustained_rate_status": sustained_status,
            "sustained_rate_assumption": "All declared flows continue indefinitely at their declared rates",
            "window_scope": "WINDOW_ALLOCATION",
            "window_assumption": ("Count releases in [0,duration); charge every whole frame, preamble and "
                                  "trailing IFG to this duration-sized allocation, with no carry-in or "
                                  "deferred cost. This is not an actual completion-deadline contract."),
            "window_status": window_status, "window_missing": missing,
            "known_wire_bytes": known_bytes,
            "total_wire_bytes": None if missing else known_bytes,
            "window_utilization": None if missing else str(occupancy),
            "serialization_us": None if missing else str(Fraction(8_000_000 * known_bytes, rate)),
            "end_to_end_latency_us": None, "schedulability_proved": False,
            "excluded": ["10BASE-T1S PLCA", "turnaround", "contention", "retries",
                         "reliability", "clock synchronization", "CPU/DMA/I/O", "VLAN tags"]}
