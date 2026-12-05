#!/usr/bin/env python3
"""Build the exact flashable R3 image only from verified generated CLB input."""
from __future__ import annotations

import hashlib
import json
import os
import pathlib
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGET = ROOT / "targets/pic18f56q35/experimental"
CONFIG = ROOT / "targets/pic18f56q35/q35_config_bits.c"
BOUNDARY = TARGET / "q35_true_cpu_less_r3_boundary.c"
MAIN = TARGET / "q35_true_cpu_less_r3_main.c"
GENERATED_C = TARGET / "generated/q35_true_cpu_less_r3_clb.c"
GENERATED_H = TARGET / "generated/q35_true_cpu_less_r3_clb.h"
PROVENANCE = ROOT / "authority/q35-true-cpu-less-r3-clb-generation.json"
AUTHORITY = ROOT / "authority/q35-true-cpu-less-r3.json"
ENGINE = ROOT / "rtl/q35_true_cpu_less_r3_engine_v2.sv"


def reviewed_mosi_route(authority: dict) -> str:
    """Require a separately reviewed exact-device route; labels are not proof."""
    routing = authority.get("silicon_constraints", {}).get("mosi_routing", {})
    route = routing.get("route")
    if not isinstance(route, str) or not route.strip() or \
            routing.get("status") != "VERIFIED_EXACT_DEVICE":
        raise ValueError("exact-device MOSI routing is unresolved")
    if route in {"RB0_VIA_CLBINxPPS", "RB0_VIA_CLBINxPPS_REQUIRED"}:
        raise ValueError("RB0 cannot connect directly to CLBINxPPS on PIC18F56Q35")
    return route


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> None:
    required = (GENERATED_C, GENERATED_H, PROVENANCE)
    missing = [str(path.relative_to(ROOT)) for path in required if not path.is_file()]
    if missing:
        raise SystemExit("missing exact generated CLB inputs: " + ", ".join(missing))

    authority = json.loads(AUTHORITY.read_text(encoding="utf-8"))
    deployment = authority.get("deployment_gate", {})
    if deployment.get("status") != "EXACT_CLB_DEVICE_IMAGE_VERIFIED" or \
            deployment.get("flashable_hex_authorized") is not True:
        raise SystemExit("authority has not authorized the exact generated CLB image")
    try:
        mosi_route = reviewed_mosi_route(authority)
    except ValueError as error:
        raise SystemExit(str(error)) from error

    provenance = json.loads(PROVENANCE.read_text(encoding="utf-8"))
    expected = {
        "target": "PIC18F56Q35",
        "generator_vendor": "Microchip Technology Inc.",
        "generated_source_sha256": sha256(GENERATED_C),
        "generated_header_sha256": sha256(GENERATED_H),
        "engine_rtl_sha256": sha256(ENGINE),
        "mosi_route": mosi_route,
    }
    for key, value in expected.items():
        if provenance.get(key) != value:
            raise SystemExit(f"generated provenance mismatch for {key}")
    if "CLB" not in str(provenance.get("generator_name", "")) or \
            "Synthesizer" not in str(provenance.get("generator_name", "")):
        raise SystemExit("generated provenance does not identify CLB Synthesizer")

    xc8_root = os.getenv("XC8_ROOT")
    dfp_root = os.getenv("PIC18F_Q_DFP_ROOT")
    if not xc8_root or not dfp_root:
        raise SystemExit("set XC8_ROOT and PIC18F_Q_DFP_ROOT")
    compiler = pathlib.Path(xc8_root) / "bin" / (
        "xc8-cc.exe" if os.name == "nt" else "xc8-cc"
    )
    pack_dir = pathlib.Path(dfp_root) / "xc8"
    if not compiler.is_file() or not pack_dir.is_dir():
        raise SystemExit("XC8 compiler or exact PIC18F-Q DFP unavailable")

    output_dir = ROOT / "build/q35-true-cpu-less-r3-flashable"
    output_dir.mkdir(parents=True, exist_ok=True)
    elf = output_dir / "q35_true_cpu_less_r3.elf"
    hex_file = output_dir / "q35_true_cpu_less_r3.hex"
    for path in (elf, hex_file):
        path.unlink(missing_ok=True)

    command = [
        str(compiler),
        "-mcpu=18F56Q35",
        f"-mdfp={pack_dir}",
        "-I" + str(TARGET),
        "-DQ35_TRUE_CPU_LESS_R3_HAVE_GENERATED_CLB=1",
        str(CONFIG),
        str(BOUNDARY),
        str(GENERATED_C),
        str(MAIN),
        "-o",
        str(elf),
    ]
    print("+", " ".join(command), flush=True)
    subprocess.run(command, check=True)

    for path in (elf, hex_file):
        if not path.is_file() or path.stat().st_size == 0:
            raise SystemExit(f"missing exact flashable artifact: {path}")

    evidence = {
        "schema_version": 1,
        "gate": "Q35_TRUE_CPU_LESS_R3_EXACT_FLASHABLE",
        "target": "PIC18F56Q35",
        "board": "EV55P36A",
        "repository": os.getenv("GITHUB_REPOSITORY"),
        "commit": os.getenv("GITHUB_SHA"),
        "compiler_identity": subprocess.check_output(
            [str(compiler), "--version"], text=True, errors="replace"
        ).strip(),
        "device_family_pack_version": os.getenv(
            "PIC18F_Q_DFP_VERSION", "1.30.487"
        ),
        "provenance_sha256": sha256(PROVENANCE),
        "artifacts": [
            {
                "path": path.relative_to(ROOT).as_posix(),
                "bytes": path.stat().st_size,
                "sha256": sha256(path),
            }
            for path in (elf, hex_file)
        ],
        "runtime_cpu": "ZERO_AFTER_INITIALIZATION",
        "physical_hil": "HIL_NOT_RUN",
    }
    evidence_path = output_dir / "flashable-build-evidence.json"
    evidence_path.write_text(
        json.dumps(evidence, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )
    print(evidence_path)


if __name__ == "__main__":
    main()
