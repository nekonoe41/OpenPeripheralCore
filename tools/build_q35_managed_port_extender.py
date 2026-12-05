#!/usr/bin/env python3
"""Exact XC8 build gate for PIC18F56Q35 managed Port Extender."""
from __future__ import annotations

import hashlib
import json
import os
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGET = ROOT / "targets/pic18f56q35/experimental"
HEADER = TARGET / "q35_managed_port_extender.h"
PROTO_H = TARGET / "q35_managed_protocol.h"
PROTO_C = TARGET / "q35_managed_protocol.c"
SOURCE = TARGET / "q35_managed_port_extender.c"
MAIN = TARGET / "q35_managed_port_extender_main.c"
CONFIG = ROOT / "targets/pic18f56q35/q35_config_bits.c"
AUTHORITY = ROOT / "authority/q35-managed-port-extender.json"


def sha256(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def read_macro(name: str) -> int:
    text = HEADER.read_text(encoding="utf-8")
    match = re.search(rf"^#define\s+{re.escape(name)}\s+UINT8_C\((0x[0-9A-Fa-f]+|\d+)\)", text, re.M)
    if match is None:
        raise SystemExit(f"missing macro {name}")
    return int(match.group(1), 0)


def main() -> None:
    xc8_root = os.getenv("XC8_ROOT")
    dfp_root = os.getenv("PIC18F_Q_DFP_ROOT")
    if not xc8_root or not dfp_root:
        raise SystemExit("set XC8_ROOT and PIC18F_Q_DFP_ROOT")

    compiler = pathlib.Path(xc8_root) / "bin/xc8-cc"
    pack_dir = pathlib.Path(dfp_root) / "xc8"
    if not compiler.is_file() or not pack_dir.is_dir():
        raise SystemExit("XC8 or DFP unavailable")

    version = ".".join(str(read_macro(name)) for name in (
        "Q35_MANAGED_IMPLEMENTATION_VERSION_MAJOR",
        "Q35_MANAGED_IMPLEMENTATION_VERSION_MINOR",
        "Q35_MANAGED_IMPLEMENTATION_VERSION_PATCH",
    ))

    out = ROOT / "build/q35-managed-port-extender"
    out.mkdir(parents=True, exist_ok=True)
    elf = out / "q35_managed_port_extender.elf"
    hex_file = out / "q35_managed_port_extender.hex"
    for path in (elf, hex_file):
        path.unlink(missing_ok=True)

    common = [str(compiler), "-mcpu=18F56Q35", f"-mdfp={pack_dir}", "-I" + str(TARGET)]
    link = [*common, str(CONFIG), str(PROTO_C), str(SOURCE), str(MAIN), "-o", str(elf)]
    print("+", " ".join(link), flush=True)
    subprocess.run(link, check=True)

    for path in (elf, hex_file):
        if not path.is_file() or path.stat().st_size == 0:
            raise SystemExit(f"missing exact artifact: {path}")

    sources = (CONFIG, HEADER, PROTO_H, PROTO_C, SOURCE, MAIN, AUTHORITY)
    evidence = {
        "schema_version": 1,
        "gate": "Q35_MANAGED_PORT_EXTENDER_EXACT_XC8",
        "target": "PIC18F56Q35",
        "board": "EV55P36A",
        "implementation_version": version,
        "protocol_version": 2,
        "repository": os.getenv("GITHUB_REPOSITORY"),
        "commit": os.getenv("GITHUB_SHA"),
        "compiler_identity": subprocess.check_output([str(compiler), "--version"], text=True, errors="replace").strip(),
        "device_family_pack": {
            "path": str(pack_dir),
            "expected_name": "Microchip.PIC18F-Q_DFP",
            "expected_version": os.getenv("PIC18F_Q_DFP_VERSION", "1.30.487"),
        },
        "sources": [
            {"path": path.relative_to(ROOT).as_posix(), "bytes": path.stat().st_size, "sha256": sha256(path)}
            for path in sources
        ],
        "artifacts": [
            {"path": path.relative_to(ROOT).as_posix(), "bytes": path.stat().st_size, "sha256": sha256(path)}
            for path in (elf, hex_file)
        ],
        "physical_hil": "HIL_NOT_RUN",
    }
    evidence_path = out / "build-evidence.json"
    evidence_path.write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(evidence_path)


if __name__ == "__main__":
    main()
