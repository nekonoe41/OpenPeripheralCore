#!/usr/bin/env python3
"""Exact-XC8 compile gate for the R3 safe integration boundary.

This deliberately does not produce an authorized flashable image.  It proves
that the safe boot/fail-closed boundary compiles for exact PIC18F56Q35 while the
official CLB-generated implementation remains a separate deployment gate.
"""
from __future__ import annotations

import hashlib
import json
import os
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGET = ROOT / "targets/pic18f56q35/experimental"
HEADER = TARGET / "q35_true_cpu_less_r3_boundary.h"
SOURCE = TARGET / "q35_true_cpu_less_r3_boundary.c"
MAIN = TARGET / "q35_true_cpu_less_r3_main.c"
CONFIG = ROOT / "targets/pic18f56q35/q35_config_bits.c"
AUTHORITY = ROOT / "authority/q35-true-cpu-less-r3.json"
MANIFEST = ROOT / "authority/q35-true-cpu-less-r3-build-manifest.json"


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def read_version() -> str:
    text = HEADER.read_text(encoding="utf-8")
    values: list[int] = []
    for suffix in ("MAJOR", "MINOR", "PATCH"):
        name = f"Q35_TRUE_CPU_LESS_R3_VERSION_{suffix}"
        match = re.search(
            rf"^#define\s+{name}\s+UINT8_C\((0x[0-9A-Fa-f]+|\d+)\)",
            text,
            re.M,
        )
        if match is None:
            raise SystemExit(f"missing version macro {name}")
        values.append(int(match.group(1), 0))
    return ".".join(str(value) for value in values)


def main() -> None:
    xc8_root = os.getenv("XC8_ROOT")
    dfp_root = os.getenv("PIC18F_Q_DFP_ROOT")
    if not xc8_root or not dfp_root:
        raise SystemExit("set XC8_ROOT and PIC18F_Q_DFP_ROOT")

    compiler = pathlib.Path(xc8_root) / "bin" / (
        "xc8-cc.exe" if os.name == "nt" else "xc8-cc"
    )
    pack_dir = pathlib.Path(dfp_root) / "xc8"
    if not compiler.is_file() or not pack_dir.is_dir():
        raise SystemExit("XC8 compiler or exact PIC18F-Q DFP is unavailable")

    authority = json.loads(AUTHORITY.read_text(encoding="utf-8"))
    deployment = authority.get("deployment_gate", {})
    if deployment.get("flashable_hex_authorized") is not False:
        raise SystemExit("boundary build expects flashable authorization false")
    if deployment.get("status") != "BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE":
        raise SystemExit("boundary build expects exact CLB image blocker")

    output_dir = ROOT / "build/q35-true-cpu-less-r3"
    output_dir.mkdir(parents=True, exist_ok=True)
    elf = output_dir / "q35_true_cpu_less_r3_boundary.elf"
    hex_file = output_dir / "q35_true_cpu_less_r3_boundary.hex"
    for path in (elf, hex_file):
        path.unlink(missing_ok=True)

    command = [
        str(compiler),
        "-mcpu=18F56Q35",
        f"-mdfp={pack_dir}",
        "-I" + str(TARGET),
        "-DQ35_TRUE_CPU_LESS_R3_ARCHITECTURE_ONLY=1",
        str(CONFIG),
        str(SOURCE),
        str(MAIN),
        "-o",
        str(elf),
    ]
    print("+", " ".join(command), flush=True)
    subprocess.run(command, check=True)

    if not elf.is_file() or elf.stat().st_size == 0:
        raise SystemExit("exact boundary ELF was not generated")

    # XC8 normally emits a HEX as a link side effect. It is deleted on purpose:
    # this boundary always returns initialization failure without generated CLB.
    hex_was_generated = hex_file.is_file() and hex_file.stat().st_size > 0
    hex_file.unlink(missing_ok=True)

    sources = (CONFIG, HEADER, SOURCE, MAIN, AUTHORITY, MANIFEST)
    evidence = {
        "schema_version": 1,
        "gate": "Q35_TRUE_CPU_LESS_R3_EXACT_XC8_BOUNDARY",
        "target": "PIC18F56Q35",
        "board": "EV55P36A",
        "implementation_version": read_version(),
        "repository": os.getenv("GITHUB_REPOSITORY"),
        "commit": os.getenv("GITHUB_SHA"),
        "compiler_identity": subprocess.check_output(
            [str(compiler), "--version"], text=True, errors="replace"
        ).strip(),
        "device_family_pack": {
            "path": str(pack_dir),
            "expected_name": "Microchip.PIC18F-Q_DFP",
            "expected_version": os.getenv("PIC18F_Q_DFP_VERSION", "1.30.487"),
        },
        "sources": [
            {
                "path": path.relative_to(ROOT).as_posix(),
                "bytes": path.stat().st_size,
                "sha256": sha256(path),
            }
            for path in sources
        ],
        "artifact": {
            "path": elf.relative_to(ROOT).as_posix(),
            "bytes": elf.stat().st_size,
            "sha256": sha256(elf),
        },
        "xc8_hex_side_effect_observed_then_deleted": hex_was_generated,
        "flashable_hex_authorized": False,
        "deployment_status": "BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE",
        "physical_hil": "HIL_NOT_RUN",
    }
    evidence_path = output_dir / "boundary-build-evidence.json"
    evidence_path.write_text(
        json.dumps(evidence, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )
    print(evidence_path)


if __name__ == "__main__":
    main()
