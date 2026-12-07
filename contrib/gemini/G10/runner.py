#!/usr/bin/env python3
"""OpenPeripheralCore G10: Independent Communication Comparison Harness.

Aggregates communication latency and jitter strictly separated by:
  - direction: one_way vs round_trip
  - segment: host, bus, mcu (plus separated end_to_end sum)
  - statistics: mean, distribution (min_observed, p25, p50, p75, p95, p99, iqr, std), max_observed

Guardrails (fail-closed):
  - Never assigns winner/ranking across synthetic/unmeasured data or mismatched
    measurement_span, axis_count, update_period_us, or direction.
  - Emits explicit COMPARISON_BLOCKED / INCOMPARABLE statuses and blocking_reasons.
  - Marks synthetic fixtures with data_provenance="synthetic_fixture" and
    hardware_benchmark_valid=false.
"""

from __future__ import annotations

import argparse
import json
import math
import statistics
import sys
from pathlib import Path
from typing import Any

SCHEMA_VERSION_INPUT = "g10.comm_trace.v1"
SCHEMA_VERSION_REPORT = "g10.comparison_report.v1"

ALLOWED_PROVENANCES = frozenset(
    {"synthetic_fixture", "unmeasured", "spec_estimate", "measured_hardware"}
)
ALLOWED_DIRECTIONS = frozenset({"one_way", "round_trip"})
SEGMENTS = ("host", "bus", "mcu")


def _round6(value: float) -> float:
    return round(float(value), 6)


def percentile_linear(sorted_values: list[float], p: float) -> float:
    """R-7 / linear-interpolation percentile on a non-empty sorted list (0 <= p <= 100)."""
    if not sorted_values:
        raise ValueError("Cannot compute percentile of empty series")
    n = len(sorted_values)
    if n == 1:
        return float(sorted_values[0])
    pos = (p / 100.0) * (n - 1)
    lo = math.floor(pos)
    hi = math.ceil(pos)
    if lo == hi:
        return float(sorted_values[lo])
    frac = pos - lo
    return float(sorted_values[lo] + frac * (sorted_values[hi] - sorted_values[lo]))


def compute_series_stats(values: list[float]) -> dict[str, Any]:
    """Compute strictly separated mean, distribution, and max_observed."""
    if not values:
        return {
            "count": 0,
            "mean": None,
            "distribution": {
                "min_observed": None,
                "p25": None,
                "p50": None,
                "p75": None,
                "p95": None,
                "p99": None,
                "iqr": None,
                "std": None,
            },
            "max_observed": None,
        }
    s = sorted(values)
    p25 = percentile_linear(s, 25.0)
    p50 = percentile_linear(s, 50.0)
    p75 = percentile_linear(s, 75.0)
    p95 = percentile_linear(s, 95.0)
    p99 = percentile_linear(s, 99.0)
    std = statistics.stdev(values) if len(values) >= 2 else 0.0
    return {
        "count": len(values),
        "mean": _round6(statistics.fmean(values)),
        "distribution": {
            "min_observed": _round6(s[0]),
            "p25": _round6(p25),
            "p50": _round6(p50),
            "p75": _round6(p75),
            "p95": _round6(p95),
            "p99": _round6(p99),
            "iqr": _round6(p75 - p25),
            "std": _round6(std),
        },
        "max_observed": _round6(s[-1]),
    }


def compute_jitter_series(values: list[float]) -> list[float]:
    """Adjacent-sample absolute delta |x[i] - x[i-1]|."""
    if len(values) < 2:
        return []
    return [abs(values[i] - values[i - 1]) for i in range(1, len(values))]


def _is_valid_nonneg_number(value: Any) -> bool:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return False
    return math.isfinite(float(value)) and float(value) >= 0.0


def load_and_aggregate_trace(path: Path) -> dict[str, Any]:
    """Load a single G10 JSONL trace file, validate integrity, and aggregate metrics."""
    errors: list[dict[str, str]] = []
    metadata: dict[str, Any] | None = None
    samples: list[dict[str, Any]] = []
    seen_seqs: set[int] = set()
    mixed_directions_found: set[str] = set()

    if not path.exists():
        return {
            "source_file": str(path),
            "run_id": path.stem,
            "aggregation_status": "REJECTED",
            "errors": [{"code": "FILE_NOT_FOUND", "message": f"Trace file not found: {path}"}],
            "metadata": None,
            "metrics": None,
        }

    with path.open("r", encoding="utf-8") as fh:
        for line_no, raw_line in enumerate(fh, start=1):
            stripped = raw_line.strip()
            if not stripped:
                continue
            try:
                rec = json.loads(stripped)
            except json.JSONDecodeError as exc:
                errors.append(
                    {"code": "INVALID_JSON", "message": f"{path.name}:{line_no}: {exc}"}
                )
                continue

            if not isinstance(rec, dict):
                errors.append(
                    {
                        "code": "INVALID_SCHEMA",
                        "message": f"{path.name}:{line_no}: record must be a JSON object",
                    }
                )
                continue

            rec_type = rec.get("record_type")
            if rec_type == "run_metadata":
                if metadata is not None:
                    errors.append(
                        {
                            "code": "DUPLICATE_METADATA",
                            "message": f"{path.name}:{line_no}: multiple run_metadata records",
                        }
                    )
                    continue
                metadata = rec
            elif rec_type == "sample":
                samples.append({"_line_no": line_no, **rec})
            else:
                errors.append(
                    {
                        "code": "INVALID_SCHEMA",
                        "message": f"{path.name}:{line_no}: unknown record_type={rec_type!r}",
                    }
                )

    if metadata is None:
        errors.append(
            {
                "code": "MISSING_METADATA",
                "message": f"{path.name}: missing required run_metadata record",
            }
        )
        return {
            "source_file": str(path),
            "run_id": path.stem,
            "aggregation_status": "REJECTED",
            "errors": errors,
            "metadata": None,
            "metrics": None,
        }

    # Validate metadata fields
    if metadata.get("schema_version") != SCHEMA_VERSION_INPUT:
        errors.append(
            {
                "code": "INVALID_SCHEMA",
                "message": (
                    f"{path.name}: schema_version must be {SCHEMA_VERSION_INPUT!r}, "
                    f"got {metadata.get('schema_version')!r}"
                ),
            }
        )

    required_meta = (
        "run_id",
        "transport_id",
        "data_provenance",
        "measurement_span",
        "direction",
        "axis_count",
        "update_period_us",
        "expected_sample_count",
    )
    for field in required_meta:
        if field not in metadata or metadata[field] is None:
            errors.append(
                {
                    "code": "INVALID_SCHEMA",
                    "message": f"{path.name}: missing metadata field {field!r}",
                }
            )

    provenance = metadata.get("data_provenance")
    if provenance not in ALLOWED_PROVENANCES:
        errors.append(
            {
                "code": "INVALID_PROVENANCE",
                "message": f"{path.name}: invalid data_provenance={provenance!r}",
            }
        )

    meta_direction = metadata.get("direction")
    if meta_direction not in ALLOWED_DIRECTIONS:
        errors.append(
            {
                "code": "INVALID_DIRECTION",
                "message": f"{path.name}: invalid direction={meta_direction!r}",
            }
        )

    axis_count = metadata.get("axis_count")
    if isinstance(axis_count, bool) or not isinstance(axis_count, int) or axis_count < 1:
        errors.append(
            {
                "code": "INVALID_SCHEMA",
                "message": f"{path.name}: axis_count must be integer >= 1",
            }
        )

    update_period_us = metadata.get("update_period_us")
    if (
        isinstance(update_period_us, bool)
        or not isinstance(update_period_us, (int, float))
        or float(update_period_us) <= 0
    ):
        errors.append(
            {
                "code": "INVALID_SCHEMA",
                "message": f"{path.name}: update_period_us must be > 0",
            }
        )

    expected_count = metadata.get("expected_sample_count")
    if isinstance(expected_count, bool) or not isinstance(expected_count, int) or expected_count < 0:
        errors.append(
            {
                "code": "INVALID_SCHEMA",
                "message": f"{path.name}: expected_sample_count must be integer >= 0",
            }
        )
        expected_count = 0

    # Validate samples
    valid_samples: list[dict[str, Any]] = []
    missing_value_count = 0
    duplicate_seq_count = 0

    for sample in samples:
        line_no = sample["_line_no"]
        s_dir = sample.get("direction")
        if s_dir not in ALLOWED_DIRECTIONS:
            errors.append(
                {
                    "code": "INVALID_DIRECTION",
                    "message": f"{path.name}:{line_no}: invalid sample direction={s_dir!r}",
                }
            )
            continue
        if meta_direction in ALLOWED_DIRECTIONS and s_dir != meta_direction:
            mixed_directions_found.add(s_dir)

        seq = sample.get("seq")
        if isinstance(seq, bool) or not isinstance(seq, int) or seq < 0:
            missing_value_count += 1
            continue
        if seq in seen_seqs:
            duplicate_seq_count += 1
            continue
        seen_seqs.add(seq)

        seg_vals: dict[str, float] = {}
        bad_seg = False
        for seg in SEGMENTS:
            raw_v = sample.get(f"{seg}_us")
            if not _is_valid_nonneg_number(raw_v):
                bad_seg = True
                break
            seg_vals[seg] = float(raw_v)
        if bad_seg:
            missing_value_count += 1
            continue

        valid_samples.append({"seq": seq, "direction": s_dir, **seg_vals})

    if mixed_directions_found:
        errors.append(
            {
                "code": "DIRECTION_MIXED",
                "message": (
                    f"{path.name}: mixed directions inside single run "
                    f"(metadata={meta_direction}, sample_other={sorted(mixed_directions_found)})"
                ),
            }
        )

    if duplicate_seq_count > 0:
        errors.append(
            {
                "code": "MISSING_SAMPLES",
                "message": f"{path.name}: {duplicate_seq_count} duplicate seq entries detected",
            }
        )

    if missing_value_count > 0:
        errors.append(
            {
                "code": "MISSING_SAMPLES",
                "message": f"{path.name}: {missing_value_count} samples have missing/invalid values",
            }
        )

    # Check sequence continuity against expected_sample_count
    if expected_count > 0:
        expected_seqs = set(range(expected_count))
        present_valid_seqs = {s["seq"] for s in valid_samples}
        missing_seqs = sorted(expected_seqs - present_valid_seqs)
        extra_seqs = sorted(present_valid_seqs - expected_seqs)
        if missing_seqs or extra_seqs or len(valid_samples) != expected_count:
            errors.append(
                {
                    "code": "MISSING_SAMPLES",
                    "message": (
                        f"{path.name}: expected {expected_count} contiguous samples (0..{expected_count - 1}), "
                        f"got {len(valid_samples)} valid; missing_seqs={missing_seqs[:10]}, extra_seqs={extra_seqs[:10]}"
                    ),
                }
            )
    elif len(valid_samples) == 0:
        errors.append(
            {
                "code": "UNMEASURED_OR_EMPTY",
                "message": f"{path.name}: trace contains 0 samples (unmeasured)",
            }
        )

    # Sort valid samples by seq for deterministic jitter calculation
    valid_samples.sort(key=lambda item: item["seq"])

    aggregation_status = "OK" if not errors else "REJECTED"

    metrics: dict[str, Any] | None = None
    if aggregation_status == "OK":
        host_vals = [s["host"] for s in valid_samples]
        bus_vals = [s["bus"] for s in valid_samples]
        mcu_vals = [s["mcu"] for s in valid_samples]
        e2e_vals = [s["host"] + s["bus"] + s["mcu"] for s in valid_samples]

        metrics = {
            "direction": meta_direction,
            "sample_count": len(valid_samples),
            "segments": {
                "host": {
                    "latency_us": compute_series_stats(host_vals),
                    "jitter_us": compute_series_stats(compute_jitter_series(host_vals)),
                },
                "bus": {
                    "latency_us": compute_series_stats(bus_vals),
                    "jitter_us": compute_series_stats(compute_jitter_series(bus_vals)),
                },
                "mcu": {
                    "latency_us": compute_series_stats(mcu_vals),
                    "jitter_us": compute_series_stats(compute_jitter_series(mcu_vals)),
                },
            },
            "end_to_end": {
                "latency_us": compute_series_stats(e2e_vals),
                "jitter_us": compute_series_stats(compute_jitter_series(e2e_vals)),
            },
        }

    return {
        "source_file": str(path),
        "run_id": metadata.get("run_id", path.stem),
        "transport_id": metadata.get("transport_id"),
        "transport_label": metadata.get("transport_label", metadata.get("transport_id")),
        "data_provenance": provenance,
        "hardware_measured": provenance == "measured_hardware",
        "conditions": {
            "measurement_span": metadata.get("measurement_span"),
            "direction": meta_direction,
            "axis_count": axis_count,
            "update_period_us": update_period_us,
            "payload_bytes": metadata.get("payload_bytes"),
            "expected_sample_count": expected_count,
        },
        "public_spec_ref": metadata.get("public_spec_ref"),
        "notes": metadata.get("notes", ""),
        "aggregation_status": aggregation_status,
        "errors": errors,
        "metrics": metrics,
    }


def _dedup_reasons(reasons: list[dict[str, str]]) -> list[dict[str, str]]:
    seen: set[tuple[str, str]] = set()
    out: list[dict[str, str]] = []
    for item in reasons:
        key = (item["code"], item["message"])
        if key not in seen:
            seen.add(key)
            out.append(item)
    return out


def compare_traces(
    trace_paths: list[Path],
    public_specs: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Aggregate and compare traces with strict fail-closed comparability guardrails."""
    runs = [load_and_aggregate_trace(p) for p in trace_paths]

    blocking_reasons: list[dict[str, str]] = []
    incomparable = False

    if not runs:
        incomparable = True
        blocking_reasons.append(
            {"code": "NO_INPUTS", "message": "At least one trace input is required."}
        )

    # 1. Propagate any per-run integrity / schema / missing-sample / mixed-direction errors
    for run in runs:
        if run["aggregation_status"] != "OK":
            incomparable = True
            for err in run["errors"]:
                blocking_reasons.append(
                    {
                        "code": err["code"],
                        "message": f"[{run['run_id']}] {err['message']}",
                    }
                )

    # 2. Check cross-run comparability axes: span, axis_count, update_period_us, direction
    valid_meta_runs = [r for r in runs if r.get("conditions") is not None]
    if len(valid_meta_runs) >= 2:
        spans = {r["conditions"]["measurement_span"] for r in valid_meta_runs}
        axes = {r["conditions"]["axis_count"] for r in valid_meta_runs}
        periods = {r["conditions"]["update_period_us"] for r in valid_meta_runs}
        directions = {r["conditions"]["direction"] for r in valid_meta_runs}

        if len(spans) > 1:
            incomparable = True
            blocking_reasons.append(
                {
                    "code": "SPAN_MISMATCH",
                    "message": f"Cannot compare runs with different measurement_span: {sorted(map(str, spans))}",
                }
            )
        if len(axes) > 1:
            incomparable = True
            blocking_reasons.append(
                {
                    "code": "AXIS_COUNT_MISMATCH",
                    "message": f"Cannot compare runs with different axis_count: {sorted(axes)}",
                }
            )
        if len(periods) > 1:
            incomparable = True
            blocking_reasons.append(
                {
                    "code": "UPDATE_PERIOD_MISMATCH",
                    "message": f"Cannot compare runs with different update_period_us: {sorted(periods)}",
                }
            )
        if len(directions) > 1:
            incomparable = True
            blocking_reasons.append(
                {
                    "code": "DIRECTION_MIXED",
                    "message": f"Cannot compare one_way and round_trip runs together: {sorted(map(str, directions))}",
                }
            )

    # 3. Provenance guardrail: never rank non-hardware-measured data
    non_hw_runs = [r for r in runs if r.get("data_provenance") != "measured_hardware"]
    if non_hw_runs:
        details = ", ".join(f"{r['run_id']}({r.get('data_provenance')})" for r in non_hw_runs)
        blocking_reasons.append(
            {
                "code": "UNMEASURED_OR_SYNTHETIC_DATA",
                "message": (
                    "Winner/ranking blocked: non-hardware-measured provenance present: "
                    f"{details}. Synthetic fixtures and public specs are never hardware benchmarks."
                ),
            }
        )

    if len(runs) == 1 and not incomparable:
        blocking_reasons.append(
            {
                "code": "INSUFFICIENT_RUNS_FOR_COMPARISON",
                "message": "Only 1 run provided; aggregation succeeded, but ranking requires >= 2 comparable runs.",
            }
        )

    blocking_reasons = _dedup_reasons(blocking_reasons)

    # Determine final statuses
    if incomparable:
        comparability_status = "INCOMPARABLE"
        ranking_status = "COMPARISON_BLOCKED"
        hardware_benchmark_valid = False
        winner: str | None = None
        ranking: list[str] = []
        common_conditions: dict[str, Any] | None = None
    else:
        first_cond = runs[0]["conditions"]
        common_conditions = {
            "measurement_span": first_cond["measurement_span"],
            "direction": first_cond["direction"],
            "axis_count": first_cond["axis_count"],
            "update_period_us": first_cond["update_period_us"],
        }
        if non_hw_runs or len(runs) < 2:
            comparability_status = "COMPARABLE_AGGREGATION_ONLY"
            ranking_status = "COMPARISON_BLOCKED"
            hardware_benchmark_valid = False
            winner = None
            ranking = []
        else:
            comparability_status = "COMPARABLE"
            ranking_status = "RANKED"
            hardware_benchmark_valid = True
            ranked_runs = sorted(
                runs,
                key=lambda r: (
                    r["metrics"]["end_to_end"]["latency_us"]["distribution"]["p99"],
                    r["metrics"]["end_to_end"]["latency_us"]["max_observed"],
                    r["metrics"]["end_to_end"]["latency_us"]["mean"],
                    r["run_id"],
                ),
            )
            ranking = [r["run_id"] for r in ranked_runs]
            winner = ranking[0]

    # Separate outputs strictly by direction
    by_direction: dict[str, list[dict[str, Any]]] = {"one_way": [], "round_trip": []}
    for run in runs:
        direction = (run.get("conditions") or {}).get("direction")
        if run["aggregation_status"] == "OK" and direction in by_direction:
            by_direction[direction].append(
                {
                    "run_id": run["run_id"],
                    "transport_id": run["transport_id"],
                    "data_provenance": run["data_provenance"],
                    "hardware_measured": run["hardware_measured"],
                    "conditions": run["conditions"],
                    "metrics": run["metrics"],
                }
            )

    referenced_specs: dict[str, Any] = {}
    if public_specs and isinstance(public_specs.get("references"), dict):
        refs = public_specs["references"]
        for run in runs:
            spec_key = run.get("public_spec_ref")
            if spec_key and spec_key in refs:
                referenced_specs[spec_key] = refs[spec_key]

    return {
        "schema_version": SCHEMA_VERSION_REPORT,
        "generated_by": "OpenPeripheralCore/contrib/gemini/G10/runner.py",
        "comparability_status": comparability_status,
        "ranking_status": ranking_status,
        "winner": winner,
        "ranking": ranking,
        "hardware_benchmark_valid": hardware_benchmark_valid,
        "blocking_reasons": blocking_reasons,
        "common_conditions": common_conditions,
        "by_direction": by_direction,
        "runs": runs,
        "public_references": referenced_specs,
    }


def render_markdown(report: dict[str, Any]) -> str:
    """Render a concise human-readable Markdown summary of the comparison report."""
    lines: list[str] = [
        "# G10 Communication Comparison Report",
        "",
        f"- comparability_status: `{report['comparability_status']}`",
        f"- ranking_status: `{report['ranking_status']}`",
        f"- hardware_benchmark_valid: `{report['hardware_benchmark_valid']}`",
        f"- winner: `{report['winner']}`",
    ]
    if report["common_conditions"]:
        cc = report["common_conditions"]
        lines.append(
            f"- common_conditions: span=`{cc['measurement_span']}`, "
            f"direction=`{cc['direction']}`, axis_count=`{cc['axis_count']}`, "
            f"update_period_us=`{cc['update_period_us']}`"
        )
    if report["blocking_reasons"]:
        lines.append("")
        lines.append("## Blocking Reasons")
        for br in report["blocking_reasons"]:
            lines.append(f"- `{br['code']}`: {br['message']}")

    for direction in ("one_way", "round_trip"):
        entries = report["by_direction"][direction]
        if not entries:
            continue
        lines.append("")
        lines.append(f"## Direction: `{direction}`")
        lines.append(
            "| run_id | provenance | segment | mean_us | p50_us | p95_us | p99_us | std_us | max_observed_us | jitter_p99_us | jitter_max_us |"
        )
        lines.append("|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|")
        for entry in entries:
            m = entry["metrics"]
            for seg in ("host", "bus", "mcu"):
                lat = m["segments"][seg]["latency_us"]
                jit = m["segments"][seg]["jitter_us"]
                lines.append(
                    f"| {entry['run_id']} | {entry['data_provenance']} | {seg} "
                    f"| {lat['mean']} | {lat['distribution']['p50']} | {lat['distribution']['p95']} "
                    f"| {lat['distribution']['p99']} | {lat['distribution']['std']} | {lat['max_observed']} "
                    f"| {jit['distribution']['p99']} | {jit['max_observed']} |"
                )
            lat = m["end_to_end"]["latency_us"]
            jit = m["end_to_end"]["jitter_us"]
            lines.append(
                f"| {entry['run_id']} | {entry['data_provenance']} | end_to_end "
                f"| {lat['mean']} | {lat['distribution']['p50']} | {lat['distribution']['p95']} "
                f"| {lat['distribution']['p99']} | {lat['distribution']['std']} | {lat['max_observed']} "
                f"| {jit['distribution']['p99']} | {jit['max_observed']} |"
            )
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="G10 communication latency/jitter comparison harness (fail-closed)."
    )
    parser.add_argument(
        "--inputs",
        nargs="+",
        required=True,
        help="One or more G10 JSONL trace files.",
    )
    parser.add_argument(
        "--specs",
        default=str(Path(__file__).resolve().parent / "specs" / "public_references.json"),
        help="Path to public_references.json metadata file.",
    )
    parser.add_argument(
        "--format",
        choices=("json", "markdown"),
        default="json",
        help="Output format (default: json).",
    )
    parser.add_argument(
        "--output",
        default=None,
        help="Optional output file path (stdout if omitted).",
    )
    parser.add_argument(
        "--strict-comparable",
        action="store_true",
        help="Exit with code 2 if comparability_status is INCOMPARABLE.",
    )
    parser.add_argument(
        "--require-ranked",
        action="store_true",
        help="Exit with code 3 if ranking_status is COMPARISON_BLOCKED.",
    )
    args = parser.parse_args(argv)

    public_specs: dict[str, Any] | None = None
    spec_path = Path(args.specs)
    if spec_path.exists():
        with spec_path.open("r", encoding="utf-8") as fh:
            public_specs = json.load(fh)

    report = compare_traces([Path(p) for p in args.inputs], public_specs=public_specs)
    rendered = (
        json.dumps(report, indent=2, ensure_ascii=False) + "\n"
        if args.format == "json"
        else render_markdown(report)
    )

    if args.output:
        Path(args.output).write_text(rendered, encoding="utf-8")
    else:
        sys.stdout.write(rendered)

    if args.strict_comparable and report["comparability_status"] == "INCOMPARABLE":
        return 2
    if args.require_ranked and report["ranking_status"] == "COMPARISON_BLOCKED":
        return 3
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
