#!/usr/bin/env python3
"""G04 multi-board documentation inspection schema, citation, and conflict validator."""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Any

try:
    import jsonschema  # type: ignore
except ImportError:  # pragma: no cover
    jsonschema = None

VALID_STATUSES = {
    "confirmed_usable",
    "confirmed_conflict_or_restricted",
    "unconfirmed",
}
REQUIRED_PERIPHERALS = ("gpio", "spi", "i2c", "i2s", "adc", "pwm")
HEX_SHA_RE = re.compile(r"^[0-9a-f]{40}$")
DATE_RE = re.compile(r"^[0-9]{4}-[0-9]{2}-[0-9]{2}$")
HTTPS_RE = re.compile(r"^https://\S+$")

DEFAULT_SCHEMA_PATH = Path(__file__).resolve().parent / "schema" / "board-doc-inspection.schema.json"
DEFAULT_DATA_DIR = Path(__file__).resolve().parent / "data"


def _check_citations(
    citations: Any,
    ref_map: dict[str, str],
    context: str,
    errors: list[str],
) -> None:
    if not isinstance(citations, list) or len(citations) == 0:
        errors.append(f"{context}: citations must be a non-empty list")
        return
    for idx, cit in enumerate(citations):
        prefix = f"{context}.citations[{idx}]"
        if not isinstance(cit, dict):
            errors.append(f"{prefix}: must be an object")
            continue
        for key in ("doc_id", "section", "page", "url"):
            val = cit.get(key)
            if not isinstance(val, str) or not val.strip():
                errors.append(f"{prefix}.{key}: must be a non-empty string")
        doc_id = cit.get("doc_id")
        url = cit.get("url")
        if isinstance(url, str) and not HTTPS_RE.match(url):
            errors.append(f"{prefix}.url: must be a valid https:// URL ({url!r})")
        if isinstance(doc_id, str):
            if doc_id not in ref_map:
                errors.append(f"{prefix}.doc_id: undeclared reference {doc_id!r}")
            elif isinstance(url, str) and ref_map[doc_id] != url:
                errors.append(
                    f"{prefix}.url: does not match references[{doc_id!r}].url "
                    f"({url!r} != {ref_map[doc_id]!r})"
                )


def validate_record(
    record: dict[str, Any],
    schema: dict[str, Any] | None = None,
    repo_root: Path | None = None,
) -> list[str]:
    """Validate a single G04 board documentation inspection record.

    Returns a list of error strings (empty list means PASS).
    """
    errors: list[str] = []
    if not isinstance(record, dict):
        return ["root: record must be a JSON object"]

    # 1. JSON Schema validation when jsonschema is available
    if schema is not None and jsonschema is not None:
        validator_cls = getattr(jsonschema, "Draft202012Validator", jsonschema.Draft7Validator)
        v = validator_cls(schema)
        for err in sorted(v.iter_errors(record), key=lambda e: list(e.path)):
            path = ".".join(str(p) for p in err.path) or "root"
            errors.append(f"schema({path}): {err.message}")

    # 2. Core required structural checks (always enforced even without jsonschema)
    required_top = (
        "schema_version",
        "package_id",
        "base_commit_sha",
        "inspected_date",
        "board_id",
        "family",
        "board",
        "target_mcu",
        "references",
        "operating_voltage",
        "clock_configuration",
        "pin_mux",
        "onboard_conflicts",
        "peripherals",
        "unverified_scope",
    )
    for field in required_top:
        if field not in record:
            errors.append(f"root: missing required field {field!r}")

    if record.get("schema_version") != 1:
        errors.append("schema_version: must be 1")
    if record.get("package_id") != "G04":
        errors.append("package_id: must be 'G04'")
    sha = record.get("base_commit_sha", "")
    if not isinstance(sha, str) or not HEX_SHA_RE.match(sha):
        errors.append(f"base_commit_sha: must be 40-char lowercase hex SHA, got {sha!r}")
    inspected_date = record.get("inspected_date", "")
    if not isinstance(inspected_date, str) or not DATE_RE.match(inspected_date):
        errors.append(f"inspected_date: must be YYYY-MM-DD, got {inspected_date!r}")

    # 3. References integrity
    ref_map: dict[str, str] = {}
    refs = record.get("references")
    if not isinstance(refs, list) or len(refs) == 0:
        errors.append("references: must be a non-empty list")
    else:
        for idx, ref in enumerate(refs):
            if not isinstance(ref, dict):
                errors.append(f"references[{idx}]: must be an object")
                continue
            doc_id = ref.get("doc_id")
            url = ref.get("url")
            if not isinstance(doc_id, str) or not doc_id.strip():
                errors.append(f"references[{idx}].doc_id: must be a non-empty string")
                continue
            if doc_id in ref_map:
                errors.append(f"references[{idx}].doc_id: duplicate doc_id {doc_id!r}")
            if not isinstance(url, str) or not HTTPS_RE.match(url):
                errors.append(f"references[{idx}].url: must be valid https:// URL")
            else:
                ref_map[doc_id] = url

    # 4. Operating voltage bounds consistency
    ov = record.get("operating_voltage")
    if isinstance(ov, dict):
        status = ov.get("status")
        if status not in VALID_STATUSES:
            errors.append(f"operating_voltage.status: invalid value {status!r}")
        _check_citations(ov.get("citations"), ref_map, "operating_voltage", errors)
        vmin = ov.get("mcu_vdd_min_v")
        vmax = ov.get("mcu_vdd_max_v")
        vdef = ov.get("board_default_v")
        vsel = ov.get("board_selectable_v")
        if all(isinstance(x, (int, float)) for x in (vmin, vmax, vdef)):
            if vmin > vmax:
                errors.append(f"operating_voltage: mcu_vdd_min_v ({vmin}) > mcu_vdd_max_v ({vmax})")
            if not (vmin <= vdef <= vmax):
                errors.append(
                    f"operating_voltage: board_default_v ({vdef}V) outside MCU range [{vmin}V, {vmax}V]"
                )
            if isinstance(vsel, list):
                if vdef not in vsel:
                    errors.append(
                        f"operating_voltage: board_default_v ({vdef}V) not in board_selectable_v ({vsel})"
                    )
                for val in vsel:
                    if not isinstance(val, (int, float)) or not (vmin <= val <= vmax):
                        errors.append(
                            f"operating_voltage: selectable voltage {val!r} outside MCU range [{vmin}V, {vmax}V]"
                        )

    # 5. Clock configuration checks
    clk = record.get("clock_configuration")
    if isinstance(clk, dict):
        if clk.get("status") not in VALID_STATUSES:
            errors.append(f"clock_configuration.status: invalid value {clk.get('status')!r}")
        _check_citations(clk.get("citations"), ref_map, "clock_configuration", errors)

    # 6. Pin mux consistency
    pin_map: dict[str, dict[str, Any]] = {}
    pkg_pin_to_mcu: dict[int, str] = {}
    pmux = record.get("pin_mux")
    target_pin_count = None
    if isinstance(record.get("target_mcu"), dict):
        pc = record["target_mcu"].get("pin_count")
        if isinstance(pc, int):
            target_pin_count = pc

    if isinstance(pmux, dict):
        _check_citations(pmux.get("citations"), ref_map, "pin_mux", errors)
        pins = pmux.get("pins")
        if not isinstance(pins, list) or len(pins) == 0:
            errors.append("pin_mux.pins: must be a non-empty list")
        else:
            for idx, pin in enumerate(pins):
                pctx = f"pin_mux.pins[{idx}]"
                if not isinstance(pin, dict):
                    errors.append(f"{pctx}: must be an object")
                    continue
                mcu_pin = pin.get("mcu_pin")
                pkg_pin = pin.get("package_pin")
                pstatus = pin.get("status")
                if pstatus not in VALID_STATUSES:
                    errors.append(f"{pctx}.status: invalid value {pstatus!r}")
                _check_citations(pin.get("citations"), ref_map, pctx, errors)
                if isinstance(mcu_pin, str):
                    if mcu_pin in pin_map:
                        errors.append(f"{pctx}: duplicate mcu_pin {mcu_pin!r}")
                    else:
                        pin_map[mcu_pin] = pin
                if isinstance(pkg_pin, int):
                    if target_pin_count is not None and not (1 <= pkg_pin <= target_pin_count):
                        errors.append(
                            f"{pctx}.package_pin: {pkg_pin} out of range 1..{target_pin_count}"
                        )
                    if pkg_pin in pkg_pin_to_mcu and pkg_pin_to_mcu[pkg_pin] != mcu_pin:
                        errors.append(
                            f"{pctx}.package_pin: package pin {pkg_pin} assigned to both "
                            f"{pkg_pin_to_mcu[pkg_pin]!r} and {mcu_pin!r}"
                        )
                    elif isinstance(mcu_pin, str):
                        pkg_pin_to_mcu[pkg_pin] = mcu_pin

    # 7. Onboard conflicts consistency
    conflicts = record.get("onboard_conflicts")
    conflict_ids: set[str] = set()
    if isinstance(conflicts, list):
        for idx, c in enumerate(conflicts):
            cctx = f"onboard_conflicts[{idx}]"
            if not isinstance(c, dict):
                errors.append(f"{cctx}: must be an object")
                continue
            cid = c.get("conflict_id")
            if isinstance(cid, str):
                if cid in conflict_ids:
                    errors.append(f"{cctx}.conflict_id: duplicate conflict_id {cid!r}")
                conflict_ids.add(cid)
            _check_citations(c.get("citations"), ref_map, cctx, errors)
            for pname in c.get("involved_pins", []):
                if pname not in pin_map:
                    errors.append(
                        f"{cctx}.involved_pins: pin {pname!r} not declared in pin_mux.pins"
                    )
            for pkey in c.get("involved_peripherals", []):
                if pkey not in REQUIRED_PERIPHERALS:
                    errors.append(
                        f"{cctx}.involved_peripherals: unknown peripheral {pkey!r}"
                    )

    # 8. Peripherals availability & conflict/unconfirmed separation rules
    periphs = record.get("peripherals")
    if not isinstance(periphs, dict):
        errors.append("peripherals: must be an object")
    else:
        for pkey in REQUIRED_PERIPHERALS:
            if pkey not in periphs:
                errors.append(f"peripherals: missing required peripheral {pkey!r}")
                continue
            p = periphs[pkey]
            pctx = f"peripherals.{pkey}"
            if not isinstance(p, dict):
                errors.append(f"{pctx}: must be an object")
                continue
            status = p.get("status")
            if status not in VALID_STATUSES:
                errors.append(f"{pctx}.status: invalid value {status!r}")
            _check_citations(p.get("citations"), ref_map, pctx, errors)

            cand_pins = p.get("candidate_pins", [])
            unconf_items = p.get("unconfirmed_items", [])
            restrictions = p.get("conflicts_or_restrictions", [])

            for cp in cand_pins:
                if cp not in pin_map:
                    errors.append(
                        f"{pctx}.candidate_pins: pin {cp!r} not declared in pin_mux.pins"
                    )

            if status == "confirmed_usable":
                if not cand_pins:
                    errors.append(
                        f"{pctx}: status is 'confirmed_usable' but candidate_pins is empty"
                    )
                else:
                    usable_cands = [
                        cp for cp in cand_pins
                        if cp in pin_map and pin_map[cp].get("status") == "confirmed_usable"
                    ]
                    if not usable_cands:
                        errors.append(
                            f"{pctx}: status is 'confirmed_usable' but none of candidate_pins "
                            f"{cand_pins} has status 'confirmed_usable' in pin_mux.pins"
                        )
            elif status == "confirmed_conflict_or_restricted":
                if not restrictions:
                    errors.append(
                        f"{pctx}: status is 'confirmed_conflict_or_restricted' but "
                        f"conflicts_or_restrictions is empty"
                    )
            elif status == "unconfirmed":
                if not unconf_items:
                    errors.append(
                        f"{pctx}: status is 'unconfirmed' but unconfirmed_items is empty"
                    )

    # 9. Unverified scope must explicitly mark items as unconfirmed
    unverified = record.get("unverified_scope")
    if not isinstance(unverified, list) or len(unverified) == 0:
        errors.append("unverified_scope: must be a non-empty list")
    else:
        for idx, item in enumerate(unverified):
            if not isinstance(item, dict) or item.get("status") != "unconfirmed":
                errors.append(f"unverified_scope[{idx}].status: must be 'unconfirmed'")

    # 10. Optional read-only cross-check against existing repository board profile
    if repo_root is not None and isinstance(record.get("board"), dict):
        ref_rel = record["board"].get("repo_profile_ref")
        if isinstance(ref_rel, str) and ref_rel.strip():
            prof_path = repo_root / ref_rel
            if not prof_path.is_file():
                errors.append(f"repo_profile_ref: referenced file not found ({ref_rel})")
            else:
                prof = json.loads(prof_path.read_text(encoding="utf-8"))
                rec_mcu = record.get("target_mcu", {}).get("part_number")
                prof_mcu = prof.get("target_device")
                if rec_mcu != prof_mcu:
                    errors.append(
                        f"repo_profile_ref: target_mcu ({rec_mcu}) != repo profile target_device ({prof_mcu})"
                    )
                prof_parts = set(prof.get("board", {}).get("part_numbers", []))
                rec_parts = set(record["board"].get("part_numbers", []))
                if not prof_parts.issubset(rec_parts):
                    errors.append(
                        f"repo_profile_ref: board part_numbers {sorted(rec_parts)} missing {sorted(prof_parts)}"
                    )
                for sig in prof.get("signals", {}).get("pwm", []):
                    sig_pin = sig.get("mcu_pin")
                    if isinstance(sig_pin, str) and sig_pin in pin_map:
                        sig_periph = sig.get("peripheral")
                        if sig_periph and sig_periph not in pin_map[sig_pin].get("alternate_functions", []):
                            errors.append(
                                f"repo_profile_ref: pin {sig_pin} alternate_functions missing {sig_periph!r}"
                            )

    return errors


def validate_paths(
    paths: list[Path],
    schema_path: Path = DEFAULT_SCHEMA_PATH,
    repo_root: Path | None = None,
) -> tuple[int, list[dict[str, Any]]]:
    schema = json.loads(schema_path.read_text(encoding="utf-8")) if schema_path.is_file() else None
    results: list[dict[str, Any]] = []
    any_fail = False
    for p in paths:
        try:
            data = json.loads(p.read_text(encoding="utf-8"))
        except Exception as exc:
            any_fail = True
            results.append({"file": str(p), "status": "FAIL", "errors": [f"json_parse: {exc}"]})
            continue
        errs = validate_record(data, schema=schema, repo_root=repo_root)
        if errs:
            any_fail = True
        periphs = data.get("peripherals", {}) if isinstance(data, dict) else {}
        summary = {k: periphs.get(k, {}).get("status", "missing") for k in REQUIRED_PERIPHERALS}
        results.append(
            {
                "file": str(p),
                "board_id": data.get("board_id") if isinstance(data, dict) else None,
                "status": "PASS" if not errs else "FAIL",
                "peripherals": summary,
                "errors": errs,
            }
        )
    return (1 if any_fail else 0), results


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate G04 board documentation inspection JSON files.")
    parser.add_argument(
        "targets",
        nargs="*",
        type=Path,
        default=[DEFAULT_DATA_DIR],
        help="JSON files or directories containing JSON files (default: contrib/gemini/G04/data)",
    )
    parser.add_argument(
        "--schema",
        type=Path,
        default=DEFAULT_SCHEMA_PATH,
        help="Path to JSON Schema file",
    )
    parser.add_argument(
        "--repo-root",
        type=Path,
        default=Path(__file__).resolve().parents[3],
        help="Repository root for read-only cross-check against boards/profiles/*",
    )
    parser.add_argument("--json", action="store_true", help="Output JSON report")
    args = parser.parse_args(argv)

    files: list[Path] = []
    for t in args.targets:
        if t.is_dir():
            files.extend(sorted(t.glob("*.json")))
        else:
            files.append(t)

    if not files:
        print("ERROR: no JSON files found to validate", file=sys.stderr)
        return 1

    code, results = validate_paths(files, schema_path=args.schema, repo_root=args.repo_root)
    if args.json:
        print(json.dumps({"exit_code": code, "results": results}, indent=2))
    else:
        for r in results:
            print(f"[{r['status']}] {r['board_id'] or r['file']} ({r['file']})")
            if r.get("peripherals"):
                pstr = ", ".join(f"{k}={v}" for k, v in r["peripherals"].items())
                print(f"  peripherals: {pstr}")
            for err in r["errors"]:
                print(f"  ERROR: {err}", file=sys.stderr)
    return code


if __name__ == "__main__":
    raise SystemExit(main())
