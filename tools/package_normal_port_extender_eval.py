#!/usr/bin/env python3
"""Assemble verified evaluation HEX/evidence/guides/host, never program a board."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
BOARDS = {
    "mc-eval": ("PIC32CM1216MC00048", "EV15N46A",
                "targets/pic32cm1216mc00048/mc_normal_extender_ev15n46a_ja.md"),
    "ck-eval": ("33CK256MP508", "DM330030",
                "targets/dspic33ck256mp508/ck_dm330030_eval_ja.md"),
    "ak106": ("33AK128MC106", "EV74H48A + EV02G02A",
              "docs/evaluation/AK_EV74H48A_EV02G02A_JA.md"),
}

def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def packaged_sources() -> dict[str, str]:
    result = {value[2]: value[2] for value in BOARDS.values()}
    result.update({
        "LICENSE": "LICENSE", "NOTICE": "NOTICE",
        "experimental/normal-port-extender/START_HERE_JA.md": "experimental/normal-port-extender/START_HERE_JA.md",
        "experimental/normal-port-extender/EVALUATION_JA.md": "experimental/normal-port-extender/EVALUATION_JA.md",
        "experimental/normal-port-extender/README.md": "experimental/normal-port-extender/README.md",
        "host/normal_port_extender_eval.py": "tools/normal_port_extender_eval.py",
        "host/normal_port_extender_frame.py": "tools/normal_port_extender_frame.py",
        "host/requirements-eval.txt": "experimental/normal-port-extender/requirements-eval.txt",
        "targets/pic32cm1216mc00048/mc_normal_extender_ev15n46a_authority.json":
            "targets/pic32cm1216mc00048/mc_normal_extender_ev15n46a_authority.json",
    })
    # Touch setup references are documentation only. The public package's BOARDS
    # allowlist intentionally excludes native Touch firmware and vendor inputs.
    for name in ("EVALUATION_JA.md", "PROTOCOL.md", "MTCH2120.md",
                 "NOTICE_MICROCHIP_TOUCH_JA.md"):
        path = "experimental/normal-port-extender/touch/" + name
        result[path] = path
    for path in ("targets/dspic33ck256mp508/ck_touch.md",
                 "targets/dspic33ck256mp508/ck_mtch2120_image.md",
                 "targets/dspic33ak512mps506/ak_touch_extender.md"):
        result[path] = path
    for target, prefix in (("pic32cm1216mc00048", "mc"), ("dspic33ck256mp508", "ck"),
                           ("dspic33ak128mc105", "ak")):
        name = f"targets/{target}/{prefix}_normal_extender.md"
        result[name] = name
    return result


def verify_evidence(folder: Path, key: str, head: str, root: Path = ROOT) -> dict:
    device, board, _ = BOARDS[key]
    evidence = json.loads((folder / "build-evidence.json").read_text())
    required = {"target": device, "source_head": head, "build_result": "PASS",
                "checkout_commit": head,
                "evaluation_board": board, "default_board_binding": "CONCRETE_EVALUATION_SAFE_BOOT",
                "session_mode": "HOST_RESERVED_EVALUATION_SESSION", "physical_hil": "NOT_RUN",
                "flash_programming": "NOT_RUN"}
    for name, expected in required.items():
        if evidence.get(name) != expected:
            raise ValueError(f"{key}: unexpected {name}: {evidence.get(name)!r}")
    seen = set()
    for item in evidence["source_inventory"]:
        path = Path(item["path"])
        if path.is_absolute() or ".." in path.parts or item["path"] in seen:
            raise ValueError("invalid source inventory path")
        seen.add(item["path"])
        data = (root / path).read_bytes()
        if digest(data) != item["sha256"] or len(data) != item["size"]:
            raise ValueError(f"{key}: source mismatch: {path}")
    required_sources = set(packaged_sources().values()) | {
        "experimental/normal-port-extender/port_extender.c",
        "tools/build_normal_port_extender.py", "tools/package_normal_port_extender_eval.py"}
    for mandatory in sorted(required_sources):
        if mandatory not in seen:
            raise ValueError(f"{key}: missing source proof: {mandatory}")
    artifacts = {item["file"]: item for item in evidence["artifacts"]}
    for suffix in (".elf", ".hex"):
        name = f"{key}_normal_extender{suffix}"
        item = artifacts[name]
        data = (folder / name).read_bytes()
        if digest(data) != item["sha256"] or len(data) != item["size"] or not data:
            raise ValueError(f"{key}: artifact mismatch: {name}")
    return evidence


def package(inputs: Path, output: Path, head: str, root: Path = ROOT) -> Path:
    if not re.fullmatch("[0-9a-f]{40}", head):
        raise ValueError("an exact 40-character source commit is required")
    files = {}
    proofs = {}
    for key, (device, board, guide) in BOARDS.items():
        folder = inputs / key
        proofs[key] = verify_evidence(folder, key, head, root)
        for suffix in (".hex", ".elf"):
            name = f"{key}_normal_extender{suffix}"
            files[f"firmware/{key}/{name}"] = (folder / name).read_bytes()
        files[f"firmware/{key}/build-evidence.json"] = (folder / "build-evidence.json").read_bytes()
    for name, source in packaged_sources().items():
        files[name] = (root / source).read_bytes()
    files["README_JA.md"] = ("# 通常 Port Extender 評価パック\n\n"
        "[配線・書き込み・評価手順](experimental/normal-port-extender/START_HERE_JA.md)\n\n"
        f"ソース: {head}\n\n"
        "GPIO/PWM/ADC の3評価構成を収録。実機書き込みと HIL は未実施です。\n"
        "ホストプログラムは任意の FT232H 転送アダプタに対応します。\n").encode()
    manifest = {"schema_version": 1, "source_head": head,
                "source_url": f"https://github.com/nekonoe41/OpenPeripheralCore/tree/{head}",
                "physical_hil": "NOT_RUN", "flash_programming": "NOT_RUN",
                "delivery_scope": "LOCAL_EVALUATION_ARTIFACT",
                "vendor_raw_libraries_included": False,
                "general_redistribution_rights": "NOT_ASSERTED",
                "windows_usb_execution": "NOT_RUN", "spi_host_adapter": "BOARD_API_BINDING_REQUIRED",
                "host_power_loss_freshness": "NOT_QUALIFIED_EVALUATION_MODE",
                "boards": {key: {"device": value[0], "board": value[1]} for key, value in BOARDS.items()},
                "files": [{"path": name, "size": len(data), "sha256": digest(data)}
                          for name, data in sorted(files.items())]}
    files["evaluation-manifest.json"] = (json.dumps(manifest, indent=2) + "\n").encode()
    files["SHA256SUMS"] = "".join(f"{digest(data)}  {name}\n" for name, data in sorted(files.items())).encode()
    output.parent.mkdir(parents=True, exist_ok=True)
    # Complete and check a temporary archive before replacing the deliverable.
    fd, temporary = tempfile.mkstemp(prefix=output.name + ".", suffix=".tmp", dir=output.parent)
    os.close(fd)
    try:
        with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED) as archive:
            for name, data in sorted(files.items()):
                archive.writestr(name, data)
        with zipfile.ZipFile(temporary) as archive:
            if archive.testzip() is not None or set(archive.namelist()) != set(files):
                raise ValueError("evaluation ZIP verification failed")
            for name, expected in files.items():
                if archive.read(name) != expected:
                    raise ValueError(f"evaluation ZIP content mismatch: {name}")
        os.replace(temporary, output)
    finally:
        Path(temporary).unlink(missing_ok=True)
    print(json.dumps({"file": str(output), "sha256": digest(output.read_bytes()),
                      "source_head": head, "files": len(files), "result": "PASS"}))
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inputs", type=Path, default=ROOT / "build/normal-port-extender")
    parser.add_argument("--output", type=Path, default=ROOT / "build/normal-port-extender-evaluation.zip")
    parser.add_argument("--head", default=os.getenv("SOURCE_COMMIT"), required=not os.getenv("SOURCE_COMMIT"))
    args = parser.parse_args()
    package(args.inputs, args.output, args.head)


if __name__ == "__main__":
    main()
