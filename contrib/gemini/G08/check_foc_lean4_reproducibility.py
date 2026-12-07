#!/usr/bin/env python3
"""Reproducibility auditor & verifier for OpenPeripheralCore AK512 FOC/LAN9253 Lean 4 proof (G08).

Read-only with respect to repository sources: never modifies verification/lean4/ or tools/foc_lean4/.
When Lean 4 execution is enabled, verification/lean4/ak512_foc_ethercat/ is copied into a temporary
directory so no .lake/ build artifacts pollute the repository tree.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any

EXPECTED_LEAN_VERSION = "4.36.0"
EXPECTED_TOOLCHAIN_STRING = f"leanprover/lean4:v{EXPECTED_LEAN_VERSION}"
ALLOWED_AXIOMS = frozenset({"propext", "Classical.choice", "Quot.sound"})

APPLY_PWM_VMA = 0x0080191C
APPLY_PWM_SIZE = 0x76
GATE_VMA = 0x00802CF0
GATE_SIZE = 0xD0
EXPECTED_DEADTIME_WORD = 0x00500050
EXPECTED_MIN_DUTY = 120
EXPECTED_MAX_DUTY = 3880
EXPECTED_ECAT_OP = 8
EXPECTED_PATCHED_DIFF_BYTES = 115

REQUIRED_PUBLIC_FILES = [
    "docs/AK512_FOC_LAN9253_LEAN4.md",
    "verification/lean4/ak512_foc_ethercat/lakefile.toml",
    "verification/lean4/ak512_foc_ethercat/DsPIC33AKVerify.lean",
    "verification/lean4/ak512_foc_ethercat/ExtractedBinaries.lean",
    "tools/foc_lean4/extract_elf_to_lean.py",
    "tools/foc_lean4/patch_binary_for_lean4.py",
    "tools/foc_lean4/verified_pwm_gate.s",
    "include/mcu_hal/foc.h",
    "include/mcu_hal/ethercat.h",
    "src/core/foc_core.c",
    "src/core/lan9253_esc.c",
    "targets/dspic33ak512mps506/ak_foc_ethercat_board.h",
    "targets/dspic33ak512mps506/ak_foc_ethercat_config_bits.c",
    "targets/dspic33ak512mps506/ak_foc_ethercat_hal.c",
    "targets/dspic33ak512mps506/ak_foc_ethercat_main.c",
    "tests/host/test_foc_lan9253.c",
]

REQUIRED_THEOREMS = [
    "DsPIC33AKVerify.normal_binary_violates_safety",
    "DsPIC33AKVerify.verified_binary_pwm_safety",
    "DsPIC33AKVerify.verified_binary_zero_shoot_through",
    "DsPIC33AKVerify.ethercat_esm_fail_closed",
]

# Expected SFR addresses used by the PWM safety gate on dsPIC33AK512MPS506
EXPECTED_GATE_SFRS = {
    "PG1DC": 0x1098,
    "PG2DC": 0x110C,
    "PG3DC": 0x1180,
    "PG1DT": 0x10BC,
    "PG2DT": 0x1130,
    "PG3DT": 0x11A4,
    "PG1IOCON2_OVRDAT_BYTE": 0x105D,
    "PG2IOCON2_OVRDAT_BYTE": 0x10D1,
    "PG3IOCON2_OVRDAT_BYTE": 0x1145,
    "PG1IOCON2_OVREN_BYTE": 0x105E,
    "PG2IOCON2_OVREN_BYTE": 0x10D2,
    "PG3IOCON2_OVREN_BYTE": 0x1146,
    "PG1STAT_UPDREQ_BYTE": 0x1054,
    "PG2STAT_UPDREQ_BYTE": 0x10C8,
    "PG3STAT_UPDREQ_BYTE": 0x113C,
}


@dataclass
class CheckResult:
    check_id: str
    category: str
    status: str  # PASS, FAIL, WARN, SKIP
    detail: str


def strip_lean_comments_and_strings(text: str) -> str:
    """Remove Lean 4 line comments (--), nested block comments (/- ... -/), and string literals."""
    out: list[str] = []
    i = 0
    n = len(text)
    block_depth = 0
    in_string = False

    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""

        if block_depth > 0:
            if ch == "/" and nxt == "-":
                block_depth += 1
                i += 2
            elif ch == "-" and nxt == "/":
                block_depth -= 1
                i += 2
            else:
                if ch == "\n":
                    out.append("\n")
                i += 1
            continue

        if in_string:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == '"':
                in_string = False
            i += 1
            continue

        if ch == "-" and nxt == "-":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and nxt == "-":
            block_depth = 1
            i += 2
            continue
        if ch == '"':
            in_string = True
            out.append('""')
            i += 1
            continue

        out.append(ch)
        i += 1

    return "".join(out)


def parse_extracted_binaries(text: str) -> dict[str, Any]:
    """Parse normal.elf / verified.elf SHA-256 comments and memory tables from ExtractedBinaries.lean."""
    norm_sha_m = re.search(r"--\s*normal\.elf\s+SHA-256:\s*([0-9a-fA-F]{64})", text)
    ver_sha_m = re.search(r"--\s*verified\.elf\s+SHA-256:\s*([0-9a-fA-F]{64})", text)

    def parse_fn(fn_name: str) -> dict[int, int]:
        m = re.search(
            rf"def\s+{re.escape(fn_name)}\s*\(addr\s*:\s*Nat\)\s*:\s*UInt16\s*:=\s*match\s+addr\s+with(.*?)\|\s*_\s*=>\s*0x0000",
            text,
            re.S,
        )
        if not m:
            raise ValueError(f"Could not parse function {fn_name} in ExtractedBinaries.lean")
        table: dict[int, int] = {}
        for addr_hex, val_hex in re.findall(r"\|\s*0x([0-9a-fA-F]+)\s*=>\s*0x([0-9a-fA-F]+)", m.group(1)):
            table[int(addr_hex, 16)] = int(val_hex, 16)
        return table

    return {
        "normal_sha256": norm_sha_m.group(1).lower() if norm_sha_m else None,
        "verified_sha256": ver_sha_m.group(1).lower() if ver_sha_m else None,
        "normal_mem": parse_fn("normalMem"),
        "verified_mem": parse_fn("verifiedMem"),
    }


def decode_bra_target(pc: int, lo: int, hi: int) -> int:
    raw24 = ((hi & 0xFF) << 16) | lo
    disp20 = raw24 >> 4
    if disp20 < 0x80000:
        return pc + 4 + disp20 * 2
    neg = 0x100000 - disp20
    return pc + 4 - neg * 2


def decode_dspic33a_at(mem: dict[int, int], pc: int) -> tuple[str, int] | None:
    """Reference Python decoder mirroring DsPIC33AKVerify.decodeAt."""
    w0 = mem.get(pc, 0)
    w1 = mem.get(pc + 2, 0)
    w2 = mem.get(pc + 4, 0)
    w3 = mem.get(pc + 6, 0)

    simple = {
        0x0000: (".neop", 2),
        0x7201: (".ret", 2),
        0x3983: (".cpImm .w3 8", 2),
        0x3904: (".cpImm .w4 0", 2),
        0x3D05: (".cpReg .w0 .w5", 2),
        0x3D06: (".cpReg .w0 .w6", 2),
        0x3D15: (".cpReg .w1 .w5", 2),
        0x3D16: (".cpReg .w1 .w6", 2),
        0x3D25: (".cpReg .w2 .w5", 2),
        0x3D26: (".cpReg .w2 .w6", 2),
    }
    if w0 in simple:
        return simple[w0]
    if (w0, w1, w2, w3) == (0x0781, 0x8000, 0x0005, 0x8050):
        return (".movImm32 .w5 120", 8)
    if (w0, w1, w2, w3) == (0xF281, 0x8000, 0x0005, 0x8060):
        return (".movImm32 .w6 3880", 8)
    if (w0, w1, w2, w3) == (0x0501, 0x8000, 0x0055, 0x8050):
        return (".movImm32 .w5 0x00500050", 8)
    if (w0, w1) == (0x033F, 0x8000):
        return (".movSl 0xcf", 4)

    hi_byte = w1 >> 8
    lo_nib = w0 & 0xF
    bra_map = {
        (0xA6, 0xA): ".Z",
        (0xA6, 0xE): ".NZ",
        (0xAA, 0x6): ".NC",
        (0xAE, 0x6): ".GTU",
        (0xAE, 0xA): ".always",
    }
    if (hi_byte, lo_nib) in bra_map:
        tgt = decode_bra_target(pc, w0, w1)
        return (f".bra {bra_map[(hi_byte, lo_nib)]} 0x{tgt:x}", 4)

    sfr_map = {
        (0x0991, 0x9401): ".storeSfr32 .w0 0x1098",
        (0x10D5, 0x9401): ".storeSfr32 .w1 0x110c",
        (0x1819, 0x9401): ".storeSfr32 .w2 0x1180",
        (0x0BD5, 0x9501): ".storeSfr32 .w5 0x10bc",
        (0x1315, 0x9501): ".storeSfr32 .w5 0x1130",
        (0x1A55, 0x9501): ".storeSfr32 .w5 0x11a4",
        (0x05E5, 0xC101): ".bclrSfr 0x105e 5",
        (0x05E1, 0xC101): ".bclrSfr 0x105e 4",
        (0x0D25, 0xC101): ".bclrSfr 0x10d2 5",
        (0x0D21, 0xC101): ".bclrSfr 0x10d2 4",
        (0x1465, 0xC101): ".bclrSfr 0x1146 5",
        (0x1461, 0xC101): ".bclrSfr 0x1146 4",
        (0x05E5, 0xC301): ".bsetSfr 0x105e 5",
        (0x05E1, 0xC301): ".bsetSfr 0x105e 4",
        (0x0D25, 0xC301): ".bsetSfr 0x10d2 5",
        (0x0D21, 0xC301): ".bsetSfr 0x10d2 4",
        (0x1465, 0xC301): ".bsetSfr 0x1146 5",
        (0x1461, 0xC301): ".bsetSfr 0x1146 4",
        (0x054D, 0xC201): ".bsetSfr 0x1054 3",
        (0x0C8D, 0xC201): ".bsetSfr 0x10c8 3",
        (0x13CD, 0xC201): ".bsetSfr 0x113c 3",
        (0x05DD, 0xE901): ".andByteSfrW0 0x105d",
        (0x0D1D, 0xE901): ".andByteSfrW0 0x10d1",
        (0x145D, 0xE901): ".andByteSfrW0 0x1145",
    }
    if (w0, w1) in sfr_map:
        return (sfr_map[(w0, w1)], 4)
    return None


def read_elf_vma_bytes(elf_bytes: bytes, vma: int, size: int) -> bytes:
    if len(elf_bytes) < 52 or elf_bytes[:4] != b"\x7fELF":
        raise ValueError("Invalid ELF magic or truncated header")
    e_phoff, = struct.unpack_from("<I", elf_bytes, 28)
    e_phentsize, e_phnum = struct.unpack_from("<HH", elf_bytes, 42)
    for i in range(e_phnum):
        poff = e_phoff + i * e_phentsize
        if poff + 32 > len(elf_bytes):
            break
        p_type, p_offset, p_vaddr, _, p_filesz, _, _, _ = struct.unpack_from("<IIIIIIII", elf_bytes, poff)
        if p_type == 1 and p_vaddr <= vma and vma + size <= p_vaddr + p_filesz:
            foff = p_offset + (vma - p_vaddr)
            return elf_bytes[foff : foff + size]
    raise ValueError(f"VMA range [0x{vma:08x}, 0x{vma + size:08x}) not found in PT_LOAD")


def read_elf_sections(elf_bytes: bytes) -> dict[str, dict[str, Any]]:
    if len(elf_bytes) < 52 or elf_bytes[:4] != b"\x7fELF":
        raise ValueError("Invalid ELF magic or truncated header")
    e_shoff, = struct.unpack_from("<I", elf_bytes, 32)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf_bytes, 46)
    if e_shoff == 0 or e_shnum == 0 or e_shstrndx >= e_shnum:
        raise ValueError("ELF has no valid section header table")
    shstr_hdr_off = e_shoff + e_shstrndx * e_shentsize
    shstr_fields = struct.unpack_from("<IIIIIIIIII", elf_bytes, shstr_hdr_off)
    shstr_data = elf_bytes[shstr_fields[4] : shstr_fields[4] + shstr_fields[5]]

    sections: dict[str, dict[str, Any]] = {}
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, _, _, sh_addralign, _ = struct.unpack_from(
            "<IIIIIIIIII", elf_bytes, off
        )
        end = shstr_data.find(b"\x00", sh_name)
        name = shstr_data[sh_name : end if end != -1 else len(shstr_data)].decode("ascii", errors="replace")
        sections[name] = {
            "type": sh_type,
            "flags": sh_flags,
            "addr": sh_addr,
            "offset": sh_offset,
            "size": sh_size,
            "align": sh_addralign,
            "data": elf_bytes[sh_offset : sh_offset + sh_size] if sh_type != 8 else b"",
        }
    return sections


def region_bytes_from_mem(mem: dict[int, int], base: int, size: int) -> bytes:
    chunks = []
    for offset in range(0, size, 2):
        addr = base + offset
        if addr not in mem:
            raise KeyError(f"Missing halfword at 0x{addr:06x}")
        chunks.append(struct.pack("<H", mem[addr]))
    return b"".join(chunks)


def check_public_files(root: Path, results: list[CheckResult]) -> None:
    missing = [rel for rel in REQUIRED_PUBLIC_FILES if not (root / rel).is_file()]
    if missing:
        results.append(CheckResult("R1_PUBLIC_FILES", "public_source", "FAIL", f"Missing files: {missing}"))
    else:
        results.append(
            CheckResult(
                "R1_PUBLIC_FILES",
                "public_source",
                "PASS",
                f"All {len(REQUIRED_PUBLIC_FILES)} required public source/doc/tool files present",
            )
        )


def check_lean_static_hygiene(root: Path, results: list[CheckResult]) -> None:
    lean_dir = root / "verification/lean4/ak512_foc_ethercat"
    lean_files = sorted(lean_dir.glob("*.lean"))
    if not lean_files:
        results.append(CheckResult("R2_LEAN_HYGIENE", "public_source", "FAIL", "No .lean files found"))
        return

    forbidden_patterns = [
        ("sorry", re.compile(r"\bsorry\b")),
        ("admit", re.compile(r"\badmit\b")),
        ("axiom", re.compile(r"^\s*(?:private\s+|protected\s+)?axiom\b", re.M)),
        ("unsafe", re.compile(r"\bunsafe\b")),
        ("implemented_by", re.compile(r"\bimplemented_by\b")),
        ("native_decide", re.compile(r"\bnative_decide\b")),
    ]
    findings: list[str] = []
    for lf in lean_files:
        cleaned = strip_lean_comments_and_strings(lf.read_text(encoding="utf-8"))
        for label, pat in forbidden_patterns:
            for m in pat.finditer(cleaned):
                line_no = cleaned[: m.start()].count("\n") + 1
                findings.append(f"{lf.name}:{line_no}: forbidden token '{label}'")

    if findings:
        results.append(CheckResult("R2_LEAN_HYGIENE", "public_source", "FAIL", "; ".join(findings)))
    else:
        results.append(
            CheckResult(
                "R2_LEAN_HYGIENE",
                "public_source",
                "PASS",
                f"0 sorry/admit/axiom/unsafe/implemented_by/native_decide across {len(lean_files)} Lean files",
            )
        )


def check_lean_toolchain(root: Path, strict_artifacts: bool, results: list[CheckResult]) -> None:
    doc_path = root / "docs/AK512_FOC_LAN9253_LEAN4.md"
    doc_text = doc_path.read_text(encoding="utf-8") if doc_path.is_file() else ""
    doc_ver_m = re.search(r"Lean\s+(\d+\.\d+\.\d+)", doc_text)
    doc_ver = doc_ver_m.group(1) if doc_ver_m else None

    tc_path = root / "verification/lean4/ak512_foc_ethercat/lean-toolchain"
    if not tc_path.is_file():
        status = "FAIL" if strict_artifacts else "WARN"
        results.append(
            CheckResult(
                "R3_LEAN_TOOLCHAIN",
                "prerequisite",
                status,
                f"lean-toolchain file missing (docs specify Lean {doc_ver}); Lake falls back to host toolchain",
            )
        )
        return

    tc_val = tc_path.read_text(encoding="utf-8").strip()
    expected = f"leanprover/lean4:v{doc_ver}" if doc_ver else EXPECTED_TOOLCHAIN_STRING
    if tc_val != expected:
        results.append(
            CheckResult(
                "R3_LEAN_TOOLCHAIN",
                "prerequisite",
                "FAIL",
                f"lean-toolchain mismatch: found '{tc_val}', expected '{expected}'",
            )
        )
    else:
        results.append(
            CheckResult(
                "R3_LEAN_TOOLCHAIN",
                "prerequisite",
                "PASS",
                f"lean-toolchain matches docs: '{tc_val}'",
            )
        )


def check_constants_and_correspondence(root: Path, results: list[CheckResult]) -> dict[str, Any] | None:
    foc_h = (root / "include/mcu_hal/foc.h").read_text(encoding="utf-8")
    eth_h = (root / "include/mcu_hal/ethercat.h").read_text(encoding="utf-8")
    gate_s = (root / "tools/foc_lean4/verified_pwm_gate.s").read_text(encoding="utf-8")
    patch_py = (root / "tools/foc_lean4/patch_binary_for_lean4.py").read_text(encoding="utf-8")
    verify_lean = (root / "verification/lean4/ak512_foc_ethercat/DsPIC33AKVerify.lean").read_text(encoding="utf-8")
    extracted_lean = (root / "verification/lean4/ak512_foc_ethercat/ExtractedBinaries.lean").read_text(encoding="utf-8")

    errors: list[str] = []

    def expect_define(header: str, name: str, expected_val: int) -> None:
        m = re.search(rf"#define\s+{re.escape(name)}\s+UINT32_C\((0x[0-9a-fA-F]+|\d+)\)", header)
        if not m:
            errors.append(f"Missing macro {name}")
            return
        actual = int(m.group(1), 0)
        if actual != expected_val:
            errors.append(f"Macro {name}={actual}, expected {expected_val}")

    expect_define(foc_h, "MCU_HAL_FOC_PWM_PERIOD_TICKS", 4000)
    expect_define(foc_h, "MCU_HAL_FOC_PWM_MIN_DUTY_TICKS", EXPECTED_MIN_DUTY)
    expect_define(foc_h, "MCU_HAL_FOC_PWM_MAX_DUTY_TICKS", EXPECTED_MAX_DUTY)
    expect_define(foc_h, "MCU_HAL_FOC_DEADTIME_MIN_TICKS", 80)
    expect_define(eth_h, "ECAT_AL_STATE_INIT", 1)
    expect_define(eth_h, "ECAT_AL_STATE_PREOP", 2)
    expect_define(eth_h, "ECAT_AL_STATE_SAFEOP", 4)
    expect_define(eth_h, "ECAT_AL_STATE_OP", EXPECTED_ECAT_OP)

    # Check assembly constants & SFR addresses
    for token in [f"#{EXPECTED_ECAT_OP}", f"#{EXPECTED_MIN_DUTY}", f"#{EXPECTED_MAX_DUTY}", f"#0x{EXPECTED_DEADTIME_WORD:08x}"]:
        if token not in gate_s:
            errors.append(f"verified_pwm_gate.s missing constant {token}")
    for sfr_name, sfr_addr in EXPECTED_GATE_SFRS.items():
        hx = f"0x{sfr_addr:04x}"
        if hx not in gate_s.lower():
            errors.append(f"verified_pwm_gate.s missing SFR {sfr_name} ({hx})")
        if hx not in verify_lean.lower():
            errors.append(f"DsPIC33AKVerify.lean missing SFR {sfr_name} ({hx})")

    # Check patcher constants
    for pat, label in [
        (r"APPLY_PWM_VMA\s*=\s*0x0080191C", "APPLY_PWM_VMA"),
        (r"APPLY_PWM_SIZE\s*=\s*0x76", "APPLY_PWM_SIZE"),
        (r"GATE_VMA\s*=\s*0x00802CF0", "GATE_VMA"),
        (r'b"LEAN4-CERT-V1\\x00\\x00\\x00"', "LEAN4-CERT-V1 magic"),
        (r"0x00500050", "deadtime word in .lean_cert"),
    ]:
        if not re.search(pat, patch_py):
            errors.append(f"patch_binary_for_lean4.py missing expected {label}")

    try:
        parsed = parse_extracted_binaries(extracted_lean)
    except Exception as exc:
        results.append(CheckResult("R4_CORRESPONDENCE", "public_source", "FAIL", f"ExtractedBinaries parse error: {exc}"))
        return None

    if not parsed["normal_sha256"] or not parsed["verified_sha256"]:
        errors.append("ExtractedBinaries.lean missing 64-hex SHA-256 header comments")

    norm_mem = parsed["normal_mem"]
    ver_mem = parsed["verified_mem"]

    try:
        norm_apply = region_bytes_from_mem(norm_mem, APPLY_PWM_VMA, APPLY_PWM_SIZE)
        ver_apply = region_bytes_from_mem(ver_mem, APPLY_PWM_VMA, APPLY_PWM_SIZE)
        ver_gate = region_bytes_from_mem(ver_mem, GATE_VMA, GATE_SIZE)
    except KeyError as exc:
        errors.append(f"ExtractedBinaries region incomplete: {exc}")
        results.append(CheckResult("R4_CORRESPONDENCE", "public_source", "FAIL", "; ".join(errors)))
        return None

    diff_bytes = sum(1 for a, b in zip(norm_apply, ver_apply) if a != b)
    if diff_bytes != EXPECTED_PATCHED_DIFF_BYTES:
        errors.append(f"Patched diff bytes mismatch: got {diff_bytes}, expected {EXPECTED_PATCHED_DIFF_BYTES}")

    # Verify trampoline and neop scrub in verifiedMem
    tramp_dec = decode_dspic33a_at(ver_mem, APPLY_PWM_VMA)
    if tramp_dec != (f".bra .always 0x{GATE_VMA:x}", 4):
        errors.append(f"Trampoline at 0x{APPLY_PWM_VMA:x} decoded as {tramp_dec}, expected bra 0x{GATE_VMA:x}")
    non_zero_scrub = [
        f"0x{addr:x}=0x{ver_mem[addr]:04x}"
        for addr in range(APPLY_PWM_VMA + 4, APPLY_PWM_VMA + APPLY_PWM_SIZE, 2)
        if ver_mem.get(addr, -1) != 0
    ]
    if non_zero_scrub:
        errors.append(f"Unscrubbed words after trampoline: {non_zero_scrub[:5]}")

    # Cross-check all dec_* theorems in DsPIC33AKVerify.lean against verifiedMem
    dec_lemmas = re.findall(
        r"@\[simp\]\s*theorem\s+dec_([0-9a-fA-F]+)\s*:\s*decodeAt\s+vmem\s+0x([0-9a-fA-F]+)\s*=\s*some\s*\(([^,]+),\s*(\d+)\)",
        verify_lean,
    )
    if len(dec_lemmas) != 58:
        errors.append(f"Expected 58 dec_* lemmas in DsPIC33AKVerify.lean, found {len(dec_lemmas)}")
    for name_hex, addr_hex, ins_str, len_str in dec_lemmas:
        addr = int(addr_hex, 16)
        if int(name_hex, 16) != addr:
            errors.append(f"dec_{name_hex} address label mismatch with 0x{addr_hex}")
        decoded = decode_dspic33a_at(ver_mem, addr)
        expected_tuple = (ins_str.strip(), int(len_str))
        if decoded != expected_tuple:
            errors.append(f"Decode mismatch at 0x{addr:x}: Python={decoded}, Lean={expected_tuple}")

    parsed["norm_apply_bytes"] = norm_apply
    parsed["ver_apply_bytes"] = ver_apply
    parsed["ver_gate_bytes"] = ver_gate
    parsed["ver_gate_sha256"] = hashlib.sha256(ver_gate).hexdigest()

    if errors:
        results.append(CheckResult("R4_CORRESPONDENCE", "public_source", "FAIL", "; ".join(errors)))
    else:
        results.append(
            CheckResult(
                "R4_CORRESPONDENCE",
                "public_source",
                "PASS",
                (
                    f"C/Asm/Lean constants, 15 SFR addresses, {len(dec_lemmas)} decode lemmas, "
                    f"115/118 B patch diff, and .lean_gate SHA-256 ({parsed['ver_gate_sha256'][:16]}...) verified"
                ),
            )
        )
    return parsed


def check_elf_artifacts(
    root: Path,
    extracted: dict[str, Any] | None,
    strict_artifacts: bool,
    results: list[CheckResult],
) -> None:
    norm_path = root / "build/ak_foc_ethercat_normal.elf"
    ver_path = root / "build/ak_foc_ethercat_verified.elf"

    missing = [str(p.relative_to(root)) for p in (norm_path, ver_path) if not p.is_file()]
    if missing:
        status = "FAIL" if strict_artifacts else "WARN"
        results.append(
            CheckResult(
                "R5_ELF_ARTIFACTS",
                "prerequisite",
                status,
                f"Compiled ELF artifacts not present (requires XC-DSC v4.00 + DFP): {missing}",
            )
        )
        return

    if extracted is None:
        results.append(CheckResult("R5_ELF_ARTIFACTS", "prerequisite", "FAIL", "ExtractedBinaries metadata unavailable"))
        return

    errors: list[str] = []
    norm_bytes = norm_path.read_bytes()
    ver_bytes = ver_path.read_bytes()

    actual_norm_sha = hashlib.sha256(norm_bytes).hexdigest()
    actual_ver_sha = hashlib.sha256(ver_bytes).hexdigest()
    if actual_norm_sha != extracted["normal_sha256"]:
        errors.append(f"normal.elf SHA-256 mismatch: actual={actual_norm_sha}, recorded={extracted['normal_sha256']}")
    if actual_ver_sha != extracted["verified_sha256"]:
        errors.append(f"verified.elf SHA-256 mismatch: actual={actual_ver_sha}, recorded={extracted['verified_sha256']}")

    try:
        elf_norm_apply = read_elf_vma_bytes(norm_bytes, APPLY_PWM_VMA, APPLY_PWM_SIZE)
        elf_ver_apply = read_elf_vma_bytes(ver_bytes, APPLY_PWM_VMA, APPLY_PWM_SIZE)
        elf_ver_gate = read_elf_vma_bytes(ver_bytes, GATE_VMA, GATE_SIZE)
        if elf_norm_apply != extracted["norm_apply_bytes"]:
            errors.append("normal.elf _mcu_hal_foc_hw_apply_pwm bytes differ from ExtractedBinaries.normalMem")
        if elf_ver_apply != extracted["ver_apply_bytes"]:
            errors.append("verified.elf trampoline/scrub bytes differ from ExtractedBinaries.verifiedMem")
        if elf_ver_gate != extracted["ver_gate_bytes"]:
            errors.append("verified.elf .lean_gate bytes differ from ExtractedBinaries.verifiedMem")
    except Exception as exc:
        errors.append(f"ELF PT_LOAD extraction error: {exc}")

    try:
        sections = read_elf_sections(ver_bytes)
        if ".lean_gate" not in sections:
            errors.append("verified.elf missing .lean_gate section")
        else:
            sg = sections[".lean_gate"]
            if sg["addr"] != GATE_VMA or sg["size"] != GATE_SIZE:
                errors.append(f".lean_gate addr/size mismatch: addr=0x{sg['addr']:x}, size={sg['size']}")
            elif sg["data"] != extracted["ver_gate_bytes"]:
                errors.append(".lean_gate section bytes differ from ExtractedBinaries.verifiedMem")

        if ".lean_cert" not in sections:
            errors.append("verified.elf missing .lean_cert section")
        else:
            sc = sections[".lean_cert"]["data"]
            if len(sc) != 64:
                errors.append(f".lean_cert length={len(sc)}, expected 64")
            else:
                magic = sc[:16]
                apply_vma, gate_vma, gate_len, deadtime_w = struct.unpack_from("<IIII", sc, 16)
                cert_sha = sc[32:64].hex()
                if magic != b"LEAN4-CERT-V1\x00\x00\x00":
                    errors.append(f".lean_cert invalid magic: {magic!r}")
                if (apply_vma, gate_vma, gate_len, deadtime_w) != (
                    APPLY_PWM_VMA,
                    GATE_VMA,
                    GATE_SIZE,
                    EXPECTED_DEADTIME_WORD,
                ):
                    errors.append(
                        f".lean_cert header mismatch: {(hex(apply_vma), hex(gate_vma), gate_len, hex(deadtime_w))}"
                    )
                if cert_sha != extracted["ver_gate_sha256"]:
                    errors.append(f".lean_cert gate SHA-256 mismatch: cert={cert_sha}, gate={extracted['ver_gate_sha256']}")
    except Exception as exc:
        errors.append(f"ELF section audit error: {exc}")

    if errors:
        results.append(CheckResult("R5_ELF_ARTIFACTS", "prerequisite", "FAIL", "; ".join(errors)))
    else:
        results.append(
            CheckResult(
                "R5_ELF_ARTIFACTS",
                "prerequisite",
                "PASS",
                "normal.elf/verified.elf SHA-256, PT_LOAD machine words, .lean_gate, and .lean_cert verified",
            )
        )


def resolve_lean_binaries(lean_bin_dir: str | None) -> tuple[str | None, str | None]:
    if lean_bin_dir:
        base = Path(lean_bin_dir)
        lean = str(base / "lean") if (base / "lean").is_file() else None
        lake = str(base / "lake") if (base / "lake").is_file() else None
        return lean, lake
    return shutil.which("lean"), shutil.which("lake")


def check_lean_execution(
    root: Path,
    lean_bin_dir: str | None,
    require_lean: bool,
    results: list[CheckResult],
) -> None:
    lean_exe, lake_exe = resolve_lean_binaries(lean_bin_dir)
    if not lean_exe or not lake_exe:
        status = "FAIL" if require_lean else "SKIP"
        results.append(
            CheckResult(
                "R6_LEAN_EXECUTION",
                "public_source",
                status,
                "lean/lake executables not found in PATH (pass --lean-bin to enable live Lean 4 check)",
            )
        )
        return

    env = os.environ.copy()
    if lean_bin_dir:
        env["PATH"] = f"{lean_bin_dir}{os.pathsep}{env.get('PATH', '')}"

    ver_proc = subprocess.run([lean_exe, "--version"], capture_output=True, text=True, env=env)
    ver_line = (ver_proc.stdout.strip() or ver_proc.stderr.strip()).splitlines()[0] if (ver_proc.stdout or ver_proc.stderr) else ""
    if ver_proc.returncode != 0 or EXPECTED_LEAN_VERSION not in ver_line:
        results.append(
            CheckResult(
                "R6_LEAN_VERSION",
                "public_source",
                "FAIL",
                f"Lean version mismatch: got '{ver_line}', expected '{EXPECTED_LEAN_VERSION}'",
            )
        )
        return

    lean_src_dir = root / "verification/lean4/ak512_foc_ethercat"
    with tempfile.TemporaryDirectory(prefix="g08_lean4_audit_") as td:
        work_dir = Path(td) / "ak512_foc_ethercat"
        shutil.copytree(lean_src_dir, work_dir)

        build_proc = subprocess.run(
            [lake_exe, "build"],
            cwd=work_dir,
            capture_output=True,
            text=True,
            env=env,
        )
        if build_proc.returncode != 0:
            err_tail = (build_proc.stderr or build_proc.stdout).strip().splitlines()[-10:]
            results.append(
                CheckResult(
                    "R6_LEAN_BUILD",
                    "public_source",
                    "FAIL",
                    f"lake build failed (rc={build_proc.returncode}): {' | '.join(err_tail)}",
                )
            )
            return

        axiom_file = work_dir / "_G08AxiomAudit.lean"
        axiom_lines = ["import DsPIC33AKVerify"] + [f"#print axioms {thm}" for thm in REQUIRED_THEOREMS]
        axiom_file.write_text("\n".join(axiom_lines) + "\n", encoding="utf-8")

        ax_proc = subprocess.run(
            [lake_exe, "env", "lean", axiom_file.name],
            cwd=work_dir,
            capture_output=True,
            text=True,
            env=env,
        )
        if ax_proc.returncode != 0:
            err_tail = (ax_proc.stderr or ax_proc.stdout).strip().splitlines()[-10:]
            results.append(
                CheckResult(
                    "R6_LEAN_AXIOMS",
                    "public_source",
                    "FAIL",
                    f"Axiom check command failed (rc={ax_proc.returncode}): {' | '.join(err_tail)}",
                )
            )
            return

        bad_axioms: list[str] = []
        seen_theorems: set[str] = set()
        for m_dep in re.finditer(r"'([^']+)'\s+depends on axioms:\s*\[([^\]]*)\]", ax_proc.stdout, re.S):
            thm = m_dep.group(1)
            seen_theorems.add(thm)
            axioms = {a.strip() for a in m_dep.group(2).split(",") if a.strip()}
            extra = sorted(axioms - ALLOWED_AXIOMS)
            if extra:
                bad_axioms.append(f"{thm}: disallowed axioms {extra}")
        for m_none in re.finditer(r"'([^']+)'\s+does not depend on any axioms", ax_proc.stdout):
            seen_theorems.add(m_none.group(1))

        missing_thms = [t for t in REQUIRED_THEOREMS if t not in seen_theorems]
        if missing_thms:
            bad_axioms.append(f"missing theorem axiom reports: {missing_thms}")

        if bad_axioms:
            results.append(CheckResult("R6_LEAN_EXECUTION", "public_source", "FAIL", "; ".join(bad_axioms)))
        else:
            results.append(
                CheckResult(
                    "R6_LEAN_EXECUTION",
                    "public_source",
                    "PASS",
                    f"{ver_line}; lake build PASS; {len(REQUIRED_THEOREMS)} theorems depend only on standard axioms {sorted(ALLOWED_AXIOMS)}",
                )
            )


def run_audit(
    root: Path,
    lean_bin_dir: str | None = None,
    strict_artifacts: bool = False,
    require_lean: bool = False,
) -> tuple[int, list[CheckResult]]:
    results: list[CheckResult] = []
    check_public_files(root, results)
    if any(r.status == "FAIL" for r in results):
        return 1, results

    check_lean_static_hygiene(root, results)
    check_lean_toolchain(root, strict_artifacts, results)
    extracted = check_constants_and_correspondence(root, results)
    check_elf_artifacts(root, extracted, strict_artifacts, results)
    check_lean_execution(root, lean_bin_dir, require_lean, results)

    exit_code = 1 if any(r.status == "FAIL" for r in results) else 0
    return exit_code, results


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="G08 AK512 FOC/LAN9253 Lean 4 reproducibility checker")
    parser.add_argument(
        "--repo-root",
        type=Path,
        default=Path(__file__).resolve().parents[3],
        help="Path to OpenPeripheralCore repository root",
    )
    parser.add_argument(
        "--lean-bin",
        type=str,
        default=None,
        help="Directory containing lean and lake binaries (optional; defaults to PATH)",
    )
    parser.add_argument(
        "--strict-artifacts",
        action="store_true",
        help="Fail if lean-toolchain or compiled build/*.elf artifacts are missing",
    )
    parser.add_argument(
        "--require-lean",
        action="store_true",
        help="Fail if lean/lake binaries are not available for live proof verification",
    )
    parser.add_argument("--json", action="store_true", help="Output structured JSON report")
    args = parser.parse_args(argv)

    rc, results = run_audit(
        root=args.repo_root.resolve(),
        lean_bin_dir=args.lean_bin,
        strict_artifacts=args.strict_artifacts,
        require_lean=args.require_lean,
    )

    if args.json:
        print(json.dumps({"exit_code": rc, "results": [asdict(r) for r in results]}, indent=2, ensure_ascii=False))
    else:
        for r in results:
            print(f"[{r.status:4s}] {r.check_id} ({r.category}): {r.detail}")
        counts = {s: sum(1 for r in results if r.status == s) for s in ("PASS", "WARN", "SKIP", "FAIL")}
        print(
            f"Summary: PASS={counts['PASS']} WARN={counts['WARN']} SKIP={counts['SKIP']} FAIL={counts['FAIL']} (exit={rc})"
        )
    return rc


if __name__ == "__main__":
    sys.exit(main())
