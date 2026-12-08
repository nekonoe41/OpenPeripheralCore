#!/usr/bin/env python3
"""Exact-device normal Extender image compile/link, never flash or HIL.

mc/ck/ak retain unresolved providers. mc-eval, ck-eval and ak106 build concrete
evaluation boards with a safe, unarmed host-session handshake at reset.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

import mcu
import configure_ck_touch
import prepare_touch_vendor

ROOT = Path(__file__).resolve().parents[1]
TARGETS = {
    "mc": {"device": "PIC32CM1216MC00048", "directory": "pic32cm1216mc00048",
           "pack": "Microchip.PIC32CM-MC_DFP", "version": "1.5.244", "compiler": "6.00",
           "sources": ["mc_normal_extender_board.c", "mc_normal_extender_spi.c",
                       "mc_normal_extender_hal.c", "mc_normal_extender_main.c", "mc_platform.c"]},
    "ck": {"device": "33CK256MP508", "directory": "dspic33ck256mp508",
           "pack": "Microchip.dsPIC33CK-MP_DFP", "version": "1.16.521", "compiler": "4.00",
           "dfp_env": "DSPIC33CK_MP_DFP_ROOT", "linker": "p33CK256MP508.gld",
           "sources": ["ck_config_bits.c", "ck_hal.c", "ck_pwm.c", "ck_normal_extender.c",
                       "ck_normal_extender_board.c", "ck_normal_extender_main.c"]},
    "ak": {"device": "33AK128MC105", "directory": "dspic33ak128mc105",
           "pack": "Microchip.dsPIC33AK-MC_DFP", "version": "1.6.272", "compiler": "4.00",
           "dfp_env": "DSPIC33AK_MC_DFP_ROOT", "linker": "p33AK128MC105.gld",
           "sources": ["ak_config_bits.c", "ak_normal_extender.c", "ak_normal_extender_hal.c",
                       "ak_normal_extender_board.c", "ak_normal_extender_main.c"]},
}
TARGETS["mc-eval"] = {**TARGETS["mc"],
    "board": "EV15N46A", "defines": ["MC_NORMAL_EXTENDER_EV15N46A"],
    "sources": ["mc_normal_extender_board.c", "mc_normal_extender_ev15n46a.c",
                "mc_normal_extender_spi.c", "mc_normal_extender_hal.c",
                "mc_normal_extender_main.c", "mc_normal_extender_platform.c"]}
TARGETS["ck-eval"] = {**TARGETS["ck"],
    "board": "DM330030", "defines": ["CK_NORMAL_EXTENDER_DM330030"],
    "sources": ["ck_config_bits.c", "ck_normal_extender_hal.c", "ck_pwm.c",
                "ck_normal_extender.c", "ck_normal_extender_board.c", "ck_normal_extender_main.c"]}
TARGETS["ak106"] = {**TARGETS["ak"], "device": "33AK128MC106",
    "directory": "dspic33ak128mc106", "linker": "p33AK128MC106.gld",
    "board": "EV74H48A + EV02G02A"}


TARGETS["ck-mtch2120"] = {**TARGETS["ck-eval"], "board": "DM330030 + EV64Z42A",
    "defines": ["CK_NORMAL_EXTENDER_DM330030", "CK_MTCH2120_TOUCH"],
    "sources": ["ck_config_bits.c", "ck_normal_extender_hal.c", "ck_pwm.c",
                "ck_normal_extender.c", "ck_mtch2120_i2c.c", "ck_mtch2120_board.c",
                "ck_mtch2120_main.c"],
    "extra_sources": ["experimental/normal-port-extender/touch/mtch2120.c",
                      "experimental/normal-port-extender/touch/pe_mtch2120.c"]}
for stage_number, stage in enumerate(("buttons", "slider", "wheel"), 1):
    TARGETS[f"ck-touch-{stage}"] = {**TARGETS["ck"],
        "board": "DM330030 + ATQT7-XPRO + ATQT1-XPRO SC wheel",
        "defines": ["CK_NORMAL_EXTENDER_DM330030", "CK_NATIVE_TOUCH"],
        "touch_stage": stage, "touch_family": "ck",
        "sources": ["ck_config_bits.c", "ck_normal_extender_hal.c", "ck_pwm.c",
                    "ck_normal_extender.c", "ck_touch_clock.c", "ck_touch_provider.c",
                    "ck_touch_board.c", "ck_touch_main.c"]}
    TARGETS[f"ak512-touch-{stage}"] = {
        "device": "33AK512MPS506", "directory": "dspic33ak512mps506",
        "pack": "Microchip.dsPIC33AK-MP_DFP", "version": "1.6.273", "compiler": "4.00",
        "dfp_env": "DSPIC33AK_MP_DFP_ROOT", "linker": "p33AK512MPS506.gld",
        "board": "EV17P63A + ATQT7-XPRO + ATQT1-XPRO SC wheel",
        "defines": [f"AK_TOUCH_STAGE={stage_number}"],
        "touch_stage": stage, "touch_family": "ak",
        "sources": ["ak_config_bits.c", "ak_touch_extender.c", "ak_touch_extender_hal.c",
                    "ak_touch_extender_board.c", "ak_touch_extender_main.c",
                    "ak_touch_hardware.c", "ak_touch_provider.c"]}


def touch_inputs(spec: dict, out: Path) -> tuple[list, list, dict | None]:
    if "touch_family" not in spec:
        return [], [], None
    configured = os.getenv("TOUCH_VENDOR_ROOT")
    if not configured:
        raise SystemExit("TOUCH_VENDOR_ROOT is required; run prepare_touch_vendor.py after accepting terms")
    vendor = Path(configured).resolve()
    proof_bytes = (vendor.parent / "vendor-input-evidence.json").read_bytes()
    if hashlib.sha256(proof_bytes).hexdigest() != prepare_touch_vendor.INVENTORY_SHA256:
        raise SystemExit("Touch vendor file inventory differs from the audited archive")
    proof = json.loads(proof_bytes)
    if proof.get("archive_sha256") != prepare_touch_vendor.ARCHIVE_SHA256 or \
            proof.get("license_sha256") != prepare_touch_vendor.LICENSE_SHA256:
        raise SystemExit("unverified Touch vendor materialization")
    root = vendor / "output/files"
    include_dirs = [root / "api/dspic/common", root / "api/dspic/features/acq",
                    root / "api/dspic/features/scroller"]
    if spec["touch_family"] == "ck":
        libraries = [root / "lib/dspic/acq/libqtm_acq_dspic33ck_mp_ptg_0x004d.X.a",
                     root / "lib/dspic/touch_key/libqtm_touch_key_dspic33ckmp_0x0002.X.a"]
        if spec["touch_stage"] != "buttons":
            libraries.append(root / "lib/dspic/scroller/libqtm_scroller_dspic33ckmp_0x000b.X.a")
        config = configure_ck_touch.generate(spec["touch_stage"], out / "config")
        include_dirs.append(config.parent)
    else:
        libraries = [root / "lib/dspic/acq/qtm_acq_dspic33ak_mp_0x0051.X.a",
                     root / "lib/dspic/touch_key/qtm_touch_key_dspic33akmp_0x0002.X.a"]
        if spec["touch_stage"] != "buttons":
            libraries.append(root / "lib/dspic/scroller/qtm_scroller_dspic33akmp_0x000b.X.a")
    expected = {entry["path"]: entry for entry in proof["files"]}
    actual = []
    for item in [*libraries, *(p for directory in include_dirs[:3] for p in directory.glob("*.h"))]:
        relative = "package/" + item.relative_to(vendor).as_posix()
        recorded = expected.get(relative)
        if not recorded or sha256(item) != recorded["sha256"] or item.stat().st_size != recorded["size"]:
            raise SystemExit(f"modified/missing pinned Touch input: {relative}")
        actual.append({"file": relative, "sha256": recorded["sha256"], "size": recorded["size"]})
    return include_dirs, libraries, {
        "package": "@mchp-mcc/touch-library", "version": "4.4.0",
        "archive_sha256": prepare_touch_vendor.ARCHIVE_SHA256, "stage": spec["touch_stage"],
        "inputs": actual, "algorithms": "OFFICIAL_ACQUISITION_KEY_SCROLLER_ARCHIVES",
        "redistribution": "GENERAL_RIGHTS_NOT_ASSERTED",
        "raw_vendor_inputs": "LOCAL_BUILD_INPUTS_ONLY"}


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(command: list[object]) -> None:
    print("+", " ".join(map(str, command)), flush=True)
    subprocess.run(list(map(str, command)), cwd=ROOT, check=True)


def pack_identity(pack_root: Path, expected_name: str, expected_version: str) -> dict:
    candidates = sorted(pack_root.glob("*.pdsc")) + sorted(pack_root.parent.glob("*.pdsc"))
    for path in candidates:
        if path.stem != expected_name:
            continue
        tree = ET.parse(path).getroot()
        releases = tree.findall("./releases/release")
        if not releases or releases[0].get("version") != expected_version:
            raise SystemExit(f"unexpected DFP release identity: {path}")
        return {"name": expected_name, "version": expected_version,
                "pdsc_sha256": sha256(path), "pdsc_file": path.name}
    raise SystemExit(f"missing expected pack identity {expected_name}.pdsc under {pack_root}")


def inventory() -> list[dict]:
    paths = [ROOT / name for name in ("AGENTS.md", "LICENSE", "NOTICE")]
    for directory in ("include", "src/core", "targets", "experimental/normal-port-extender",
                      "tests/port_extender", "tools", ".github/workflows", "docs/evaluation", "boards"):
        paths.extend(p for p in (ROOT / directory).rglob("*") if p.is_file()
                     and "__pycache__" not in p.parts and p.suffix != ".pyc")
    return [{"path": p.relative_to(ROOT).as_posix(), "size": p.stat().st_size,
             "sha256": sha256(p)} for p in sorted(set(paths))]


def build(key: str) -> Path:
    spec = TARGETS[key]
    out = ROOT / "build/normal-port-extender" / key
    out.mkdir(parents=True, exist_ok=True)
    elf = out / f"{key}_normal_extender.elf"
    hex_file = elf.with_suffix(".hex")
    evidence = out / "build-evidence.json"
    # A failed resolution/build must never leave stale success evidence.
    for path in (elf, hex_file, evidence):
        path.unlink(missing_ok=True)
    # Source archives remain buildable without inventing a Git identity.
    # The complete per-file source inventory below binds that build instead.
    checkout_commit = None
    if (ROOT / ".git").exists():
        checkout_commit = subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    source_head = os.getenv("SOURCE_COMMIT", os.getenv("GITHUB_SHA")) or checkout_commit
    if os.getenv("GITHUB_ACTIONS") == "true" and (
            not checkout_commit or source_head != checkout_commit):
        raise SystemExit("CI checkout must equal the advertised source head")
    target = ROOT / "targets" / spec["directory"]
    common = [ROOT / "src/core/time.c", ROOT / "src/core/adc_math.c",
              ROOT / "src/core/pwm_math.c", ROOT / "src/core/touch.c", ROOT / "experimental/normal-port-extender/port_extender.c",
              ROOT / "experimental/normal-port-extender/pe_spi_transport.c"]
    sources = [target / name for name in spec["sources"]] + common
    sources += [ROOT / name for name in spec.get("extra_sources", [])]
    vendor_includes, vendor_libraries, vendor_proof = touch_inputs(spec, out)
    if key in ("mc", "mc-eval"):
        compiler, pack_root, bin2hex, linker, startup, system = mcu.resolve_xc32_toolchain(mcu.PIC32CM_TARGETS["mc"])
        arguments = [f"-mprocessor={spec['device']}", f"-mdfp={pack_root}"]
        sources.insert(0, system)
        authority = [linker, startup, system]
    else:
        compiler, compiler_pack, bin2hex, linker = mcu.resolve_dsc_toolchain(spec["dfp_env"], spec["linker"])
        pack_root = compiler_pack.parent
        arguments = [f"-mcpu={spec['device']}", f"-mdfp={compiler_pack}", "-T", linker]
        authority = [linker]
    identity = subprocess.check_output([str(compiler), "--version"], text=True).strip()
    if spec["compiler"] not in identity:
        raise SystemExit(f"expected compiler {spec['compiler']}, got {identity.splitlines()[0]}")
    dfp = pack_identity(pack_root, spec["pack"], spec["version"])
    for source in sources:
        if not source.is_file():
            raise SystemExit(f"missing image input: {source}")
    command = [compiler, *arguments, "-std=c99", "-Wall", "-Wextra",
               *["-D" + define for define in spec.get("defines", [])],
               "-I" + str(ROOT / "include"), "-I" + str(target),
               "-I" + str(ROOT / "experimental/normal-port-extender"),
               *["-I" + str(path) for path in vendor_includes],
               *sources, *vendor_libraries, "-Wl,-Map=" + str(elf.with_suffix(".map")), "-o", elf]
    run(command)
    hex_command = [bin2hex, elf] if key in ("mc", "mc-eval") else [bin2hex, f"-mdfp={compiler_pack}", elf]
    run(hex_command)
    for artifact in (elf, hex_file):
        if not artifact.is_file() or artifact.stat().st_size == 0:
            raise SystemExit(f"missing build output: {artifact}")
    result = {"schema_version": 1, "generated_utc": datetime.now(timezone.utc).isoformat(),
              "target": spec["device"], "source_head": source_head,
              "checkout_commit": checkout_commit,
              "gate": "EXACT_DEVICE_SLAVE_IMAGE_COMPILE_LINK_ONLY", "build_result": "PASS",
              "compiler_identity": identity, "device_family_pack": dfp,
              "compile_link_command": list(map(str, command)),
              "hex_command": list(map(str, hex_command)),
              "default_board_binding": "CONCRETE_EVALUATION_SAFE_BOOT" if "board" in spec else "UNRESOLVED_FAIL_CLOSED",
              "evaluation_board": spec.get("board"),
              "session_mode": "HOST_RESERVED_EVALUATION_SESSION" if "board" in spec else "BOARD_DURABLE_EPOCH_REQUIRED",
              "flash_programming": "NOT_RUN",
              "physical_hil": "NOT_RUN", "electrical_timing": "NOT_RUN",
              "touch_vendor": vendor_proof,
              "firmware_distribution": "LOCAL_BUILD_VENDOR_TERMS_APPLY" if vendor_proof else "LOCAL_EVALUATION_ARTIFACT",
              "host_tests": "SEPARATE_WORKFLOW_JOB", "image_sources": [p.relative_to(ROOT).as_posix() if p.is_relative_to(ROOT) else p.name for p in sources],
              "authority": [{"file": p.name, "sha256": sha256(p)} for p in authority],
              "artifacts": [{"file": p.name, "size": p.stat().st_size, "sha256": sha256(p)} for p in (elf, hex_file)],
              "source_inventory": inventory()}
    evidence.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
    print(f"{key}: EXACT_DEVICE_SLAVE_IMAGE_COMPILE_LINK_ONLY; board={spec.get('board', 'unresolved')}; HIL NOT_RUN")
    return evidence


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=TARGETS)
    build(parser.parse_args().target)


if __name__ == "__main__":
    main()
