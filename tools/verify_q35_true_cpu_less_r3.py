#!/usr/bin/env python3
"""Fail-closed architecture and deployment verifier for Q35 true CPU-less R3."""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import shutil
import subprocess
import sys
from typing import Any
from build_q35_true_cpu_less_r3_flashable import reviewed_mosi_route

ROOT = pathlib.Path(__file__).resolve().parents[1]
AUTHORITY_PATH = ROOT / "authority/q35-true-cpu-less-r3.json"
MANIFEST_PATH = ROOT / "authority/q35-true-cpu-less-r3-build-manifest.json"
DOC_PATH = ROOT / "docs/q35-true-cpu-less-r3.md"
MODEL_PATH = ROOT / "tools/q35_true_cpu_less_r3_model.py"
HOST_TEST = ROOT / "tests/host/test_q35_true_cpu_less_r3_final.py"
ENGINE = ROOT / "rtl/q35_true_cpu_less_r3_engine_v2.sv"
FRONTEND = ROOT / "rtl/q35_true_cpu_less_r3_spi_frontend.sv"
TOP = ROOT / "rtl/q35_true_cpu_less_r3_top_v2.sv"
ENGINE_TB = ROOT / "tests/rtl/tb_q35_true_cpu_less_r3_engine_v2.sv"
TOP_TB = ROOT / "tests/rtl/tb_q35_true_cpu_less_r3_top_final.sv"
BOUNDARY_H = ROOT / "targets/pic18f56q35/experimental/q35_true_cpu_less_r3_boundary.h"
BOUNDARY_C = ROOT / "targets/pic18f56q35/experimental/q35_true_cpu_less_r3_boundary.c"
BOUNDARY_MAIN = ROOT / "targets/pic18f56q35/experimental/q35_true_cpu_less_r3_main.c"
GENERATED_C = ROOT / "targets/pic18f56q35/experimental/generated/q35_true_cpu_less_r3_clb.c"
GENERATED_H = ROOT / "targets/pic18f56q35/experimental/generated/q35_true_cpu_less_r3_clb.h"
PROVENANCE = ROOT / "authority/q35-true-cpu-less-r3-clb-generation.json"


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def require(checks: list[tuple[str, bool]], name: str, condition: bool) -> None:
    checks.append((name, bool(condition)))


def require_regex(
    checks: list[tuple[str, bool]], name: str, text: str, pattern: str
) -> None:
    require(checks, name, re.search(pattern, text, re.M | re.S) is not None)


def forbid_regex(
    checks: list[tuple[str, bool]], name: str, text: str, pattern: str
) -> None:
    require(checks, name, re.search(pattern, text, re.M | re.S) is None)


def run(command: list[str], *, cwd: pathlib.Path = ROOT) -> None:
    print("+", " ".join(command), flush=True)
    subprocess.run(command, cwd=cwd, check=True)


def parse_yosys_stat(path: pathlib.Path, module: str) -> dict[str, Any]:
    raw = json.loads(path.read_text(encoding="utf-8"))
    modules = raw.get("modules")
    if not isinstance(modules, dict):
        raise SystemExit(f"Yosys JSON lacks modules object: {path}")

    # Yosys 0.33 emits ordinary Verilog identifiers with a leading escape
    # (for example "\\q35_true_cpu_less_r3_engine_v2") while some newer
    # releases emit the plain spelling. Accept exactly those two canonical
    # representations; do not fall back to an arbitrary sole module.
    module_key = module if module in modules else f"\\{module}"
    if module_key not in modules:
        available = ", ".join(sorted(str(key) for key in modules))
        raise SystemExit(
            f"Yosys JSON lacks module {module}; available=[{available}]: {path}"
        )

    entry = modules[module_key]
    by_type = entry.get("num_cells_by_type", {})
    if not isinstance(by_type, dict):
        by_type = {}
    lut_count = sum(
        int(value)
        for key, value in by_type.items()
        if "LUT" in key.upper() or key == "$lut"
    )
    ff_count = sum(
        int(value)
        for key, value in by_type.items()
        if any(token in key.upper() for token in ("DFF", "SDFF", "ADFF"))
    )
    return {
        "module": module,
        "yosys_module_key": module_key,
        "num_wires": int(entry.get("num_wires", 0)),
        "num_cells": int(entry.get("num_cells", 0)),
        "num_cells_by_type": by_type,
        "generic_4lut_cells": lut_count,
        "flip_flop_cells": ff_count,
        "ble_lower_bound": max(lut_count, ff_count),
    }


def run_rtl_tests(build: pathlib.Path) -> None:
    iverilog = shutil.which("iverilog")
    vvp = shutil.which("vvp")
    if not iverilog or not vvp:
        raise SystemExit("iverilog and vvp are required for --run-tests")

    engine_exe = build / "engine-v2.vvp"
    run(
        [
            iverilog,
            "-g2012",
            "-Wall",
            "-s",
            "tb_q35_true_cpu_less_r3_engine_v2",
            "-o",
            str(engine_exe),
            str(ENGINE),
            str(ENGINE_TB),
        ]
    )
    run([vvp, str(engine_exe)])

    top_exe = build / "top-final.vvp"
    run(
        [
            iverilog,
            "-g2012",
            "-Wall",
            "-s",
            "tb_q35_true_cpu_less_r3_top_final",
            "-o",
            str(top_exe),
            str(ENGINE),
            str(FRONTEND),
            str(TOP),
            str(TOP_TB),
        ]
    )
    run([vvp, str(top_exe)])


def run_yosys(build: pathlib.Path) -> list[dict[str, Any]]:
    yosys = shutil.which("yosys")
    if not yosys:
        raise SystemExit("yosys is required for --run-yosys")

    reports: list[dict[str, Any]] = []
    targets = [
        (
            "q35_true_cpu_less_r3_engine_v2",
            [ENGINE],
            build / "yosys-engine.json",
        ),
        (
            "q35_true_cpu_less_r3_top_v2",
            [ENGINE, FRONTEND, TOP],
            build / "yosys-top.json",
        ),
    ]
    for module, sources, output in targets:
        source_args = " ".join(str(path) for path in sources)
        script = (
            f"read_verilog -sv {source_args}; "
            f"hierarchy -check -top {module}; "
            "proc; flatten; opt; memory; opt; techmap; opt; "
            "abc -lut 4; clean; "
            f"tee -o {output} stat -json"
        )
        run([yosys, "-q", "-p", script])
        reports.append(parse_yosys_stat(output, module))
    return reports


def validate_provenance(checks: list[tuple[str, bool]], authority: dict[str, Any]) -> dict[str, Any] | None:
    if not (GENERATED_C.is_file() and GENERATED_H.is_file() and PROVENANCE.is_file()):
        return None
    try:
        provenance = json.loads(PROVENANCE.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        require(checks, "generated CLB provenance parses", False)
        return None

    require(checks, "generated provenance exact target",
            provenance.get("target") == "PIC18F56Q35")
    require(checks, "generated provenance official generator",
            provenance.get("generator_vendor") == "Microchip Technology Inc.")
    require(checks, "generated provenance names CLB Synthesizer",
            "CLB" in str(provenance.get("generator_name", "")) and
            "Synthesizer" in str(provenance.get("generator_name", "")))
    require(checks, "generated source hash pinned",
            provenance.get("generated_source_sha256") == sha256(GENERATED_C))
    require(checks, "generated header hash pinned",
            provenance.get("generated_header_sha256") == sha256(GENERATED_H))
    require(checks, "generated RTL input hash pinned",
            provenance.get("engine_rtl_sha256") == sha256(ENGINE))
    try:
        route = reviewed_mosi_route(authority)
        route_matches = provenance.get("mosi_route") == route
    except ValueError:
        route_matches = False
    require(checks, "generated input matches reviewed exact-device MOSI route",
            route_matches)
    return provenance


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--run-tests", action="store_true")
    parser.add_argument("--run-yosys", action="store_true")
    parser.add_argument("--require-flashable", action="store_true")
    parser.add_argument("--output", type=pathlib.Path)
    args = parser.parse_args()

    required = [
        AUTHORITY_PATH, MANIFEST_PATH, DOC_PATH, MODEL_PATH, HOST_TEST,
        ENGINE, FRONTEND, TOP, ENGINE_TB, TOP_TB, BOUNDARY_H, BOUNDARY_C,
        BOUNDARY_MAIN,
    ]
    checks: list[tuple[str, bool]] = []
    for path in required:
        require(checks, f"required file exists: {path.relative_to(ROOT)}", path.is_file())
    if any(not path.is_file() for path in required):
        failed = [name for name, passed in checks if not passed]
        raise SystemExit("missing required R3 files: " + ", ".join(failed))

    authority = json.loads(AUTHORITY_PATH.read_text(encoding="utf-8"))
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    doc = DOC_PATH.read_text(encoding="utf-8")
    model = MODEL_PATH.read_text(encoding="utf-8")
    engine = ENGINE.read_text(encoding="utf-8")
    frontend = FRONTEND.read_text(encoding="utf-8")
    top = TOP.read_text(encoding="utf-8")
    boundary = BOUNDARY_C.read_text(encoding="utf-8")
    boundary_main = BOUNDARY_MAIN.read_text(encoding="utf-8")

    require(checks, "authority exact target", authority.get("target") == "PIC18F56Q35")
    require(checks, "authority exact board", authority.get("board") == "EV55P36A")
    require(checks, "authority implementation version",
            authority.get("implementation_version") == "0.3.0-prehil")
    require(checks, "authority protocol v2", authority.get("command_protocol_version") == 2)
    require(checks, "authority physical HIL open", authority.get("physical_hil") == "HIL_NOT_RUN")
    require(checks, "runtime CPU policy is zero",
            str(authority.get("runtime_cpu_policy", "")).startswith("ZERO_AFTER_INITIALIZATION"))

    command_wire = authority.get("command_wire", {})
    require(checks, "authority fixed 64-bit command", command_wire.get("frame_bits") == 64)
    require(checks, "authority known vector",
            command_wire.get("known_vector") == "A5 01 01 A5 80 02 00 5A")
    deployment = authority.get("deployment_gate", {})
    require(checks, "authority deployment blocked by default",
            deployment.get("status") == "BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE")
    require(checks, "authority does not authorize HEX",
            deployment.get("flashable_hex_authorized") is False)
    require(checks, "A0 direct SDI1 forbidden",
            authority.get("silicon_constraints", {}).get("a0_erratum", {}).get(
                "clb_direct_sdi1_input") == "FORBIDDEN")

    require(checks, "manifest final engine selected",
            "rtl/q35_true_cpu_less_r3_engine_v2.sv" in manifest.get("final_rtl", []))
    require(checks, "manifest final top selected",
            "rtl/q35_true_cpu_less_r3_top_v2.sv" in manifest.get("final_rtl", []))
    require(checks, "draft engine excluded",
            "rtl/q35_true_cpu_less_r3_engine.sv" in
            manifest.get("superseded_not_build_inputs", []))

    require_regex(checks, "doc states runtime zero CPU", doc,
                  r"zero runtime CPU.*No ISR.*no runtime polling")
    require_regex(checks, "doc preserves HIL boundary", doc, r"HIL_NOT_RUN")
    require_regex(checks, "doc preserves exact image block", doc,
                  r"BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE")
    require_regex(checks, "doc forbids direct SDI1", doc,
                  r"direct `SDI1` is\s+forbidden")
    require_regex(checks, "doc distinguishes logical output from pin readback", doc,
                  r"not claimed to be an independent electrical\s+sample of PORTD")

    require_regex(checks, "model protocol version two", model,
                  r"PROTOCOL_VERSION\s*=\s*0x02")
    require_regex(checks, "model known field validation", model,
                  r"bad_magic.*bad_flags.*bad_version.*bad_reserved.*bad_crc")
    require_regex(checks, "engine exact frame length", engine,
                  r"rx_count\s*==\s*7'd63.*rx_count\s*==\s*7'd64")
    require_regex(checks, "engine command CRC", engine,
                  r"crc8_next_bit.*rx_crc.*rx_crc_match")
    require_regex(checks, "engine version validation", engine,
                  r"mosi_bit\s*!=\s*select_msb_bit\(PROTOCOL_VERSION")
    require_regex(checks, "engine timeout invalidates active command", engine,
                  r"frame_active\s*&&\s*!frame_end_pulse.*response_abort\s*<=\s*1'b1")
    require_regex(checks, "engine abort blocks command commit", engine,
                  r"if\s*\(response_abort\).*else if\s*\(!wire_valid_at_frame_end\)")
    require_regex(checks, "engine timer-first effective enable", engine,
                  r"effective_output_enabled\s*=\s*output_enabled\s*&&\s*!lease_timeout_pulse")
    require_regex(checks, "engine PWM done effective busy", engine,
                  r"effective_pwm_busy\s*=\s*pwm_busy\s*&&\s*!pwm_apply_done_pulse")
    require_regex(checks, "engine busy reject has no side effect", engine,
                  r"else if\s*\(reject_for_pwm_busy\).*No accepted-state")
    require_regex(checks, "engine response CRC online", engine,
                  r"tx_crc_if_sampled.*rx_count\s*<\s*7'd56")
    require_regex(checks, "engine abort corrupts response CRC", engine,
                  r"tx_in_crc.*response_abort\s*\?\s*~tx_payload_bit")
    require_regex(checks, "frontend synchronizes raw SPI", frontend,
                  r"ss_meta.*ss_sync.*sck_meta.*sck_sync.*mosi_meta.*mosi_sync")
    require_regex(checks, "top binds final engine", top,
                  r"q35_true_cpu_less_r3_engine_v2\s+engine")

    combined_runtime = "\n".join((engine, frontend, top, boundary, boundary_main))
    forbid_regex(checks, "no runtime interrupt declaration", combined_runtime,
                 r"__interrupt|ISR\s*\(")
    forbid_regex(checks, "no runtime polling loop", combined_runtime,
                 r"while\s*\([^)]*\)|for\s*\(\s*;\s*;\s*\)")
    forbid_regex(checks, "no managed ISR reuse", combined_runtime,
                 r"q35_managed_port_extender_isr")

    generated_provenance = validate_provenance(checks, authority)
    generated_complete = generated_provenance is not None
    if args.require_flashable:
        require(checks, "exact generated CLB image present", generated_complete)
        require(checks, "authority explicitly authorizes flashable HEX",
                deployment.get("flashable_hex_authorized") is True and
                deployment.get("status") == "EXACT_CLB_DEVICE_IMAGE_VERIFIED")
    else:
        require(checks, "deployment boundary is honest",
                generated_complete or (
                    deployment.get("flashable_hex_authorized") is False and
                    deployment.get("status") == "BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE"
                ))

    build = ROOT / "build/q35-true-cpu-less-r3"
    build.mkdir(parents=True, exist_ok=True)

    if args.run_tests:
        run([sys.executable, str(HOST_TEST)])
        run_rtl_tests(build)
        checks.append(("behavioral and RTL regressions passed", True))

    synthesis_reports: list[dict[str, Any]] = []
    if args.run_yosys:
        synthesis_reports = run_yosys(build)
        engine_report = next(
            report for report in synthesis_reports
            if report["module"] == "q35_true_cpu_less_r3_engine_v2"
        )
        require(checks, "generic engine BLE lower-bound within 128",
                engine_report["ble_lower_bound"] <= 128)

    failed = [name for name, passed in checks if not passed]
    for name, passed in checks:
        print(("PASS" if passed else "FAIL"), "-", name)

    evidence = {
        "schema_version": 1,
        "gate": "Q35_TRUE_CPU_LESS_R3_ARCHITECTURE",
        "target": "PIC18F56Q35",
        "board": "EV55P36A",
        "implementation_version": "0.3.0-prehil",
        "command_protocol_version": 2,
        "physical_hil": "HIL_NOT_RUN",
        "runtime_cpu": "ZERO_AFTER_INITIALIZATION",
        "deployment_status": (
            "EXACT_CLB_DEVICE_IMAGE_PRESENT"
            if generated_complete
            else "BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE"
        ),
        "flashable_hex_authorized": bool(
            generated_complete and deployment.get("flashable_hex_authorized") is True
        ),
        "source_hashes": {
            path.relative_to(ROOT).as_posix(): sha256(path)
            for path in required
        },
        "synthesis": synthesis_reports,
        "failure_count": len(failed),
        "checks": [
            {"description": name, "passed": passed}
            for name, passed in checks
        ],
    }
    output = args.output or build / "architecture-evidence.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
    print(output)

    if failed:
        raise SystemExit(
            f"Q35 true CPU-less R3 verifier: FAIL ({len(failed)}/{len(checks)})"
        )
    print(f"Q35 true CPU-less R3 verifier: PASS ({len(checks)} checks)")


if __name__ == "__main__":
    main()
