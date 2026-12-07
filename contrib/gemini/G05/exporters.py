# SPDX-License-Identifier: Apache-2.0
"""CSV and IEEE 1364 VCD exporters for OpenPeripheralCore G05 reference model."""

from __future__ import annotations

import csv
import io
from typing import List, Optional, Tuple

from capture_model import CaptureSummary, NO_HW_PERF_DISCLAIMER, Sample, TimeBase

VCD_ASCII_START = 33  # '!'
VCD_ASCII_BASE = 94   # '!' (33) .. '~' (126)


def encode_vcd_id(index: int) -> str:
    """Encode 0-based channel index into an IEEE 1364 VCD identifier code."""
    if index < 0:
        raise ValueError("index must be >= 0")
    chars: List[str] = []
    n = index
    while True:
        chars.append(chr(VCD_ASCII_START + (n % VCD_ASCII_BASE)))
        n //= VCD_ASCII_BASE
        if n == 0:
            break
        n -= 1
    return "".join(reversed(chars))


def _unwrap_timestamps_us(
    samples: Tuple[Sample, ...], timebase: TimeBase
) -> List[int]:
    """Unwrap modular mcu_hal_tick_t timestamps into monotonic microseconds."""
    if not samples:
        return []
    out: List[int] = [0]
    acc_ticks = 0
    prev_tick = samples[0].tick
    for sample in samples[1:]:
        delta = timebase.elapsed(sample.tick, prev_tick)
        acc_ticks += delta
        out.append(acc_ticks * timebase.resolution_us)
        prev_tick = sample.tick
    return out


def _channel_char(sample: Sample, ch_idx: int, missing_char: str) -> str:
    if sample.missing or sample.values is None:
        return missing_char
    return "1" if (sample.values & (1 << ch_idx)) else "0"


def export_csv(summary: CaptureSummary, include_metadata: bool = True) -> str:
    """Export CaptureSummary to deterministic LF-delimited CSV."""
    buf = io.StringIO()
    if include_metadata:
        trig_tick = "none" if summary.trigger_tick is None else str(summary.trigger_tick)
        trig_seq = "none" if summary.trigger_seq is None else str(summary.trigger_seq)
        buf.write(f"# disclaimer: {NO_HW_PERF_DISCLAIMER}\n")
        buf.write(
            "# meta: "
            f"state={summary.state},"
            f"resolution_us={summary.timebase.resolution_us},"
            f"triggered={int(summary.triggered)},"
            f"trigger_seq={trig_seq},"
            f"trigger_tick={trig_tick},"
            f"wrap_count={summary.wrap_count},"
            f"missing_count={summary.missing_count},"
            f"overflow={int(summary.overflow)},"
            f"overflow_lost_count={summary.overflow_lost_count}\n"
        )

    writer = csv.writer(buf, lineterminator="\n")
    header = ["seq", "tick", "rel_time_us", "missing"] + [c.name for c in summary.channels]
    writer.writerow(header)

    rel_times_us = _unwrap_timestamps_us(summary.samples, summary.timebase)
    for sample, rel_us in zip(summary.samples, rel_times_us):
        row = [
            str(sample.seq),
            str(sample.tick),
            str(rel_us),
            "1" if sample.missing else "0",
        ]
        for ch_idx in range(len(summary.channels)):
            row.append(_channel_char(sample, ch_idx, "X"))
        writer.writerow(row)
    return buf.getvalue()


def export_vcd(
    summary: CaptureSummary,
    date_str: str = "2026-12-07",
    scope_name: str = "mcu_hal_capture",
) -> str:
    """Export CaptureSummary to IEEE 1364-2001/2005 Value Change Dump (VCD)."""
    lines: List[str] = [
        f"$date {date_str} $end",
        "$version OpenPeripheralCore G05 Reference Model (host-only; no hardware perf claim) $end",
        (
            "$comment "
            f"{NO_HW_PERF_DISCLAIMER} | "
            f"state={summary.state} triggered={int(summary.triggered)} "
            f"trigger_tick={summary.trigger_tick} wrap_count={summary.wrap_count} "
            f"missing_count={summary.missing_count} overflow={int(summary.overflow)} "
            f"overflow_lost_count={summary.overflow_lost_count} "
            "$end"
        ),
        "$timescale 1us $end",
        f"$scope module {scope_name} $end",
    ]

    vcd_ids = [encode_vcd_id(i) for i in range(len(summary.channels))]
    for ch, vid in zip(summary.channels, vcd_ids):
        lines.append(f"$var wire 1 {vid} {ch.name} $end")
    lines.append("$upscope $end")
    lines.append("$enddefinitions $end")

    if not summary.samples:
        return "\n".join(lines) + "\n"

    rel_times_us = _unwrap_timestamps_us(summary.samples, summary.timebase)

    # Initial state at first captured sample
    first = summary.samples[0]
    prev_bits = [_channel_char(first, i, "x") for i in range(len(summary.channels))]
    lines.append(f"#{rel_times_us[0]}")
    lines.append("$dumpvars")
    for bit, vid in zip(prev_bits, vcd_ids):
        lines.append(f"{bit}{vid}")
    lines.append("$end")

    last_emitted_t: Optional[int] = rel_times_us[0]
    for sample, t_us in zip(summary.samples[1:], rel_times_us[1:]):
        curr_bits = [_channel_char(sample, i, "x") for i in range(len(summary.channels))]
        changes = [
            f"{curr}{vid}"
            for prev, curr, vid in zip(prev_bits, curr_bits, vcd_ids)
            if curr != prev
        ]
        if changes:
            lines.append(f"#{t_us}")
            lines.extend(changes)
            last_emitted_t = t_us
        prev_bits = curr_bits

    # Preserve total capture window length if final sample had no transitions.
    if rel_times_us[-1] != last_emitted_t:
        lines.append(f"#{rel_times_us[-1]}")

    return "\n".join(lines) + "\n"
