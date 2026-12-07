#!/usr/bin/env python3
"""Positive and negative test suite for G08 AK512 FOC/LAN9253 Lean 4 reproducibility checker."""

from __future__ import annotations

import hashlib
import importlib.util
import os
import re
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path

G08_DIR = Path(__file__).resolve().parent
REPO_ROOT = G08_DIR.parents[2]
sys.path.insert(0, str(G08_DIR))

import check_foc_lean4_reproducibility as checker  # noqa: E402


def build_synthetic_elf(
    segments: list[tuple[int, bytes]],
    extra_sections: list[tuple[str, int, int, int, bytes]] | None = None,
) -> bytes:
    """Build a minimal little-endian ELF32 file with PT_LOAD segments and optional sections.

    extra_sections entries: (name, sh_type, sh_flags, sh_addr, data)
    """
    extra_sections = extra_sections or []
    buf = bytearray(52)  # ELF32 header placeholder

    def align4() -> int:
        while len(buf) % 4 != 0:
            buf.append(0)
        return len(buf)

    ph_entries: list[bytes] = []
    for vma, payload in segments:
        off = align4()
        buf.extend(payload)
        ph_entries.append(struct.pack("<IIIIIIII", 1, off, vma, vma, len(payload), len(payload), 5, 2))

    shstr = bytearray(b"\x00.shstrtab\x00")
    sec_records: list[tuple[int, int, int, int, int, int]] = []
    for name, sh_type, sh_flags, sh_addr, data in extra_sections:
        name_off = len(shstr)
        shstr.extend(name.encode("ascii") + b"\x00")
        data_off = align4()
        buf.extend(data)
        sec_records.append((name_off, sh_type, sh_flags, sh_addr, data_off, len(data)))

    shstr_off = align4()
    buf.extend(shstr)

    e_phoff = align4()
    for ph in ph_entries:
        buf.extend(ph)

    e_shoff = align4()
    # Section 0: SHT_NULL
    buf.extend(struct.pack("<IIIIIIIIII", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0))
    # Section 1: .shstrtab
    buf.extend(struct.pack("<IIIIIIIIII", 1, 3, 0, 0, shstr_off, len(shstr), 0, 0, 1, 0))
    # Extra sections
    for name_off, sh_type, sh_flags, sh_addr, data_off, data_len in sec_records:
        buf.extend(struct.pack("<IIIIIIIIII", name_off, sh_type, sh_flags, sh_addr, data_off, data_len, 0, 0, 4, 0))

    e_shnum = 2 + len(sec_records)
    e_shstrndx = 1

    e_ident = b"\x7fELF\x01\x01\x01" + b"\x00" * 9
    ehdr = struct.pack(
        "<16sHHIIIIIHHHHHH",
        e_ident,
        2,  # ET_EXEC
        0x76,  # EM_DSPIC30F / placeholder machine
        1,  # EV_CURRENT
        checker.APPLY_PWM_VMA,
        e_phoff,
        e_shoff,
        0,
        52,
        32,
        len(ph_entries),
        40,
        e_shnum,
        e_shstrndx,
    )
    buf[:52] = ehdr
    return bytes(buf)


def copy_minimal_repo(dst: Path) -> None:
    """Copy only the files needed by the G08 checker into an isolated temp directory."""
    for rel in checker.REQUIRED_PUBLIC_FILES:
        src_file = REPO_ROOT / rel
        dst_file = dst / rel
        dst_file.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src_file, dst_file)


def populate_synthetic_artifacts(repo_dir: Path, write_toolchain: bool = True) -> dict[str, bytes]:
    """Synthesize matching normal.elf, verified.elf (with .lean_gate and .lean_cert), and update SHA comments."""
    eb_path = repo_dir / "verification/lean4/ak512_foc_ethercat/ExtractedBinaries.lean"
    eb_text = eb_path.read_text(encoding="utf-8")
    parsed = checker.parse_extracted_binaries(eb_text)

    norm_apply = checker.region_bytes_from_mem(parsed["normal_mem"], checker.APPLY_PWM_VMA, checker.APPLY_PWM_SIZE)
    ver_apply = checker.region_bytes_from_mem(parsed["verified_mem"], checker.APPLY_PWM_VMA, checker.APPLY_PWM_SIZE)
    ver_gate = checker.region_bytes_from_mem(parsed["verified_mem"], checker.GATE_VMA, checker.GATE_SIZE)

    norm_elf = build_synthetic_elf([(checker.APPLY_PWM_VMA, norm_apply)])
    gate_sha = hashlib.sha256(ver_gate).digest()
    cert_payload = (
        b"LEAN4-CERT-V1\x00\x00\x00"
        + struct.pack(
            "<IIII",
            checker.APPLY_PWM_VMA,
            checker.GATE_VMA,
            len(ver_gate),
            checker.EXPECTED_DEADTIME_WORD,
        )
        + gate_sha
    )
    ver_elf = build_synthetic_elf(
        [(checker.APPLY_PWM_VMA, ver_apply), (checker.GATE_VMA, ver_gate)],
        extra_sections=[
            (".lean_gate", 1, 6, checker.GATE_VMA, ver_gate),
            (".lean_cert", 1, 0, 0, cert_payload),
        ],
    )

    build_dir = repo_dir / "build"
    build_dir.mkdir(parents=True, exist_ok=True)
    (build_dir / "ak_foc_ethercat_normal.elf").write_bytes(norm_elf)
    (build_dir / "ak_foc_ethercat_verified.elf").write_bytes(ver_elf)

    # Update header SHA-256 comments in the temp copy of ExtractedBinaries.lean to match synthetic ELFs
    eb_updated = re.sub(
        r"--\s*normal\.elf\s+SHA-256:\s*[0-9a-fA-F]{64}",
        f"-- normal.elf   SHA-256: {hashlib.sha256(norm_elf).hexdigest()}",
        eb_text,
    )
    eb_updated = re.sub(
        r"--\s*verified\.elf\s+SHA-256:\s*[0-9a-fA-F]{64}",
        f"-- verified.elf SHA-256: {hashlib.sha256(ver_elf).hexdigest()}",
        eb_updated,
    )
    eb_path.write_text(eb_updated, encoding="utf-8")

    if write_toolchain:
        tc_path = repo_dir / "verification/lean4/ak512_foc_ethercat/lean-toolchain"
        tc_path.write_text(checker.EXPECTED_TOOLCHAIN_STRING + "\n", encoding="utf-8")

    return {"norm_elf": norm_elf, "ver_elf": ver_elf, "ver_gate": ver_gate}


def get_lean_bin_dir() -> str | None:
    return os.environ.get("G08_LEAN_BIN")


class TestG08Reproducibility(unittest.TestCase):
    def test_01_public_repo_audit_pass_with_expected_warnings(self) -> None:
        lean_bin = get_lean_bin_dir()
        rc, results = checker.run_audit(
            REPO_ROOT,
            lean_bin_dir=lean_bin,
            strict_artifacts=False,
            require_lean=bool(lean_bin),
        )
        by_id = {r.check_id: r for r in results}
        self.assertEqual(rc, 0, f"Unexpected failure on public repo: {results}")
        self.assertEqual(by_id["R1_PUBLIC_FILES"].status, "PASS")
        self.assertEqual(by_id["R2_LEAN_HYGIENE"].status, "PASS")
        self.assertEqual(by_id["R3_LEAN_TOOLCHAIN"].status, "WARN")
        self.assertEqual(by_id["R4_CORRESPONDENCE"].status, "PASS")
        self.assertEqual(by_id["R5_ELF_ARTIFACTS"].status, "WARN")
        if lean_bin:
            self.assertEqual(by_id["R6_LEAN_EXECUTION"].status, "PASS")

    def test_02_synthetic_elf_strict_pass_and_extractor_roundtrip(self) -> None:
        with tempfile.TemporaryDirectory(prefix="g08_pos_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            artifacts = populate_synthetic_artifacts(root, write_toolchain=True)

            # Verify upstream tools/foc_lean4/extract_elf_to_lean.py functions on synthetic ELFs
            spec = importlib.util.spec_from_file_location(
                "extract_elf_to_lean", root / "tools/foc_lean4/extract_elf_to_lean.py"
            )
            assert spec and spec.loader
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            extracted_gate = mod.read_vma_bytes(artifacts["ver_elf"], checker.GATE_VMA, checker.GATE_SIZE)
            self.assertEqual(extracted_gate, artifacts["ver_gate"])

            rc, results = checker.run_audit(root, lean_bin_dir=None, strict_artifacts=True, require_lean=False)
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 0, f"Strict audit failed on valid synthetic artifacts: {results}")
            self.assertEqual(by_id["R3_LEAN_TOOLCHAIN"].status, "PASS")
            self.assertEqual(by_id["R5_ELF_ARTIFACTS"].status, "PASS")

    def test_03_negative_sorry_injection_detected(self) -> None:
        lean_bin = get_lean_bin_dir()
        with tempfile.TemporaryDirectory(prefix="g08_neg_sorry_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            verify_path = root / "verification/lean4/ak512_foc_ethercat/DsPIC33AKVerify.lean"
            text = verify_path.read_text(encoding="utf-8")
            # Replace ethercat_esm_fail_closed proof body with sorry
            tampered = re.sub(
                r"(theorem ethercat_esm_fail_closed.*?esmNext cur req wdtOk faultMask ≠ 8 := by).*?(end DsPIC33AKVerify)",
                r"\1\n  sorry\n\n\2",
                text,
                flags=re.S,
            )
            self.assertNotEqual(text, tampered)
            verify_path.write_text(tampered, encoding="utf-8")

            rc, results = checker.run_audit(root, lean_bin_dir=lean_bin, strict_artifacts=False, require_lean=bool(lean_bin))
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 1)
            self.assertEqual(by_id["R2_LEAN_HYGIENE"].status, "FAIL")
            self.assertIn("sorry", by_id["R2_LEAN_HYGIENE"].detail)
            if lean_bin:
                self.assertEqual(by_id["R6_LEAN_EXECUTION"].status, "FAIL")
                self.assertIn("sorryAx", by_id["R6_LEAN_EXECUTION"].detail)

    def test_04_negative_unverified_axiom_detected(self) -> None:
        lean_bin = get_lean_bin_dir()
        with tempfile.TemporaryDirectory(prefix="g08_neg_axiom_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            verify_path = root / "verification/lean4/ak512_foc_ethercat/DsPIC33AKVerify.lean"
            text = verify_path.read_text(encoding="utf-8")
            injected = (
                "axiom g08_unverified_ax (cur req faultMask : UInt32) (wdtOk : Bool) : "
                "esmNext cur req wdtOk faultMask ≠ 8\n\n"
            )
            tampered = re.sub(
                r"(theorem ethercat_esm_fail_closed.*?esmNext cur req wdtOk faultMask ≠ 8 := by).*?(end DsPIC33AKVerify)",
                injected + r"\1\n  intro _\n  exact g08_unverified_ax cur req faultMask wdtOk\n\n\2",
                text,
                flags=re.S,
            )
            self.assertNotEqual(text, tampered)
            verify_path.write_text(tampered, encoding="utf-8")

            rc, results = checker.run_audit(root, lean_bin_dir=lean_bin, strict_artifacts=False, require_lean=bool(lean_bin))
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 1)
            self.assertEqual(by_id["R2_LEAN_HYGIENE"].status, "FAIL")
            self.assertIn("axiom", by_id["R2_LEAN_HYGIENE"].detail)
            if lean_bin:
                self.assertEqual(by_id["R6_LEAN_EXECUTION"].status, "FAIL")
                self.assertIn("g08_unverified_ax", by_id["R6_LEAN_EXECUTION"].detail)

    def test_05_negative_elf_sha256_mismatch_detected(self) -> None:
        with tempfile.TemporaryDirectory(prefix="g08_neg_sha_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            populate_synthetic_artifacts(root, write_toolchain=True)

            norm_path = root / "build/ak_foc_ethercat_normal.elf"
            norm_path.write_bytes(norm_path.read_bytes() + b"\x00")

            rc, results = checker.run_audit(root, strict_artifacts=True)
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 1)
            self.assertEqual(by_id["R5_ELF_ARTIFACTS"].status, "FAIL")
            self.assertIn("SHA-256 mismatch", by_id["R5_ELF_ARTIFACTS"].detail)

    def test_06_negative_machine_word_constant_tamper_detected(self) -> None:
        with tempfile.TemporaryDirectory(prefix="g08_neg_word_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            eb_path = root / "verification/lean4/ak512_foc_ethercat/ExtractedBinaries.lean"
            eb_text = eb_path.read_text(encoding="utf-8")
            tampered = eb_text.replace("| 0x802d40 => 0x0501", "| 0x802d40 => 0x0502", 1)
            self.assertNotEqual(eb_text, tampered)
            eb_path.write_text(tampered, encoding="utf-8")

            rc, results = checker.run_audit(root, strict_artifacts=False)
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 1)
            self.assertEqual(by_id["R4_CORRESPONDENCE"].status, "FAIL")
            self.assertIn("Decode mismatch at 0x802d40", by_id["R4_CORRESPONDENCE"].detail)

    def test_07_negative_lean_cert_digest_mismatch_detected(self) -> None:
        with tempfile.TemporaryDirectory(prefix="g08_neg_cert_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            populate_synthetic_artifacts(root, write_toolchain=True)

            ver_path = root / "build/ak_foc_ethercat_verified.elf"
            raw = bytearray(ver_path.read_bytes())
            idx = raw.index(b"LEAN4-CERT-V1\x00\x00\x00")
            raw[idx + 32] ^= 0xFF  # flip first byte of gate SHA-256 inside .lean_cert
            ver_path.write_bytes(bytes(raw))

            # Update verified.elf SHA-256 comment so ELF SHA passes, isolating .lean_cert check
            eb_path = root / "verification/lean4/ak512_foc_ethercat/ExtractedBinaries.lean"
            eb_text = eb_path.read_text(encoding="utf-8")
            eb_text = re.sub(
                r"--\s*verified\.elf\s+SHA-256:\s*[0-9a-fA-F]{64}",
                f"-- verified.elf SHA-256: {hashlib.sha256(raw).hexdigest()}",
                eb_text,
            )
            eb_path.write_text(eb_text, encoding="utf-8")

            rc, results = checker.run_audit(root, strict_artifacts=True)
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 1)
            self.assertEqual(by_id["R5_ELF_ARTIFACTS"].status, "FAIL")
            self.assertIn(".lean_cert gate SHA-256 mismatch", by_id["R5_ELF_ARTIFACTS"].detail)

    def test_08_negative_missing_elf_artifacts_detected_strict(self) -> None:
        with tempfile.TemporaryDirectory(prefix="g08_neg_missing_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            populate_synthetic_artifacts(root, write_toolchain=True)
            (root / "build/ak_foc_ethercat_verified.elf").unlink()

            rc, results = checker.run_audit(root, strict_artifacts=True)
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 1)
            self.assertEqual(by_id["R5_ELF_ARTIFACTS"].status, "FAIL")
            self.assertIn("ak_foc_ethercat_verified.elf", by_id["R5_ELF_ARTIFACTS"].detail)

    def test_09_negative_lean_toolchain_missing_and_mismatch(self) -> None:
        with tempfile.TemporaryDirectory(prefix="g08_neg_tc_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            populate_synthetic_artifacts(root, write_toolchain=False)

            rc_missing, res_missing = checker.run_audit(root, strict_artifacts=True)
            by_id_m = {r.check_id: r for r in res_missing}
            self.assertEqual(rc_missing, 1)
            self.assertEqual(by_id_m["R3_LEAN_TOOLCHAIN"].status, "FAIL")
            self.assertIn("missing", by_id_m["R3_LEAN_TOOLCHAIN"].detail)

            tc_path = root / "verification/lean4/ak512_foc_ethercat/lean-toolchain"
            tc_path.write_text("leanprover/lean4:v4.20.0\n", encoding="utf-8")
            rc_mismatch, res_mismatch = checker.run_audit(root, strict_artifacts=True)
            by_id_mm = {r.check_id: r for r in res_mismatch}
            self.assertEqual(rc_mismatch, 1)
            self.assertEqual(by_id_mm["R3_LEAN_TOOLCHAIN"].status, "FAIL")
            self.assertIn("mismatch", by_id_mm["R3_LEAN_TOOLCHAIN"].detail)

    def test_10_negative_c_header_constant_drift_detected(self) -> None:
        with tempfile.TemporaryDirectory(prefix="g08_neg_drift_") as td:
            root = Path(td)
            copy_minimal_repo(root)
            foc_h = root / "include/mcu_hal/foc.h"
            text = foc_h.read_text(encoding="utf-8")
            tampered = text.replace("UINT32_C(3880)", "UINT32_C(3900)", 1)
            self.assertNotEqual(text, tampered)
            foc_h.write_text(tampered, encoding="utf-8")

            rc, results = checker.run_audit(root, strict_artifacts=False)
            by_id = {r.check_id: r for r in results}
            self.assertEqual(rc, 1)
            self.assertEqual(by_id["R4_CORRESPONDENCE"].status, "FAIL")
            self.assertIn("MCU_HAL_FOC_PWM_MAX_DUTY_TICKS=3900", by_id["R4_CORRESPONDENCE"].detail)


if __name__ == "__main__":
    unittest.main(verbosity=2)
