"""Exact, valid-window integer correlation on one already acquired capture.

Host reference only: not an ultrasonic acquisition/physics model.
"""

from collections import deque
from dataclasses import dataclass, field
from typing import Iterable

INT16_MIN = -(1 << 15)
INT16_MAX = (1 << 15) - 1
INT64_MAX = (1 << 63) - 1



def check_accumulator_bound(coefficient_l1: int) -> int:
    """Prove a conservative absolute partial-sum bound for any int16 input.

    Every partial sum is bounded by 32768 * sum(abs(coefficients)); triangle
    inequality also covers a folded symmetric pair. A value of 2**63 itself is
    rejected, even though -2**63 alone is representable.
    """
    if type(coefficient_l1) is not int or coefficient_l1 < 0:
        raise ValueError("coefficient L1 norm must be a nonnegative integer")
    bound = 32768 * coefficient_l1
    if bound > INT64_MAX:
        raise ValueError("worst-case accumulator bound exceeds INT64_MAX")
    return bound



def _sample(value: int) -> int:
    if type(value) is not int or not INT16_MIN <= value <= INT16_MAX:
        raise ValueError("samples and template must be int16 integers, not bool/float")
    return value


@dataclass(frozen=True)
class CorrelationPlan:
    """Immutable template/configuration; validation and bound are paid once.

    A signed output narrowing occurs only AFTER each complete int64 dot product.
    Any narrowing saturation marks the capture invalid; correlations and peak
    remain available for diagnosis. Threshold applies to absolute correlation;
    the earliest index wins ties, including positive/negative ties.
    """
    template: tuple[int, ...]
    threshold: int = 1
    output_bits: int = 64
    max_accumulator_abs: int = field(init=False)

    def __post_init__(self):
        values = tuple(_sample(value) for value in self.template)
        if not values or not any(values):
            raise ValueError("template must be nonempty and not identically zero")
        if type(self.threshold) is not int or not 1 <= self.threshold <= INT64_MAX:
            raise ValueError("threshold must be a positive int64 integer")
        if type(self.output_bits) is not int or not 2 <= self.output_bits <= 64:
            raise ValueError("output_bits must be an integer in [2, 64]")
        object.__setattr__(self, "template", values)
        object.__setattr__(self, "max_accumulator_abs",
                           check_accumulator_bound(sum(abs(v) for v in values)))


@dataclass(frozen=True)
class CorrelationResult:
    correlations: tuple[int, ...]
    peak_index: int | None
    peak_value: int | None
    peak_strength: int
    saturated: bool
    valid: bool
    invalid_reason: str | None


class _Outputs:
    def __init__(self, plan: CorrelationPlan):
        self.plan = plan
        self.values = []
        self.peak_index = None
        self.peak_value = None
        self.peak_strength = 0
        self.saturated = False

    def append(self, accumulator: int):
        low = -(1 << (self.plan.output_bits - 1))
        high = (1 << (self.plan.output_bits - 1)) - 1
        value = min(high, max(low, accumulator))
        self.saturated |= value != accumulator
        strength = abs(value)
        if self.peak_index is None or strength > self.peak_strength:
            self.peak_index = len(self.values)
            self.peak_value = value
            self.peak_strength = strength
        self.values.append(value)

    def finish(self) -> CorrelationResult:
        reason = ("INSUFFICIENT_SAMPLES" if not self.values else
                  "SATURATED" if self.saturated else
                  "BELOW_THRESHOLD" if self.peak_strength < self.plan.threshold else None)
        return CorrelationResult(tuple(self.values), self.peak_index,
                                 self.peak_value, self.peak_strength,
                                 self.saturated, reason is None, reason)


def correlate_streaming(plan: CorrelationPlan,
                        samples: Iterable[int]) -> CorrelationResult:
    """Strong baseline: O(M) sliding window, reused template, online peak.

    No full capture or product/correlation intermediate array is required.
    The returned correlation array is an explicit diagnostic output, not scratch.
    Python deque avoids moving an M-element array for every new sample.
    """
    width = len(plan.template)
    window = deque(maxlen=width)
    output = _Outputs(plan)
    for value in samples:
        window.append(_sample(value))
        if len(window) == width:
            output.append(sum(a * b for a, b in zip(plan.template, window)))
    return output.finish()


