"""Unit and CLI tests for OpenPeripheralCore G09 five-domain CI evidence checker."""
from __future__ import annotations

import copy
import hashlib
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

G09_ROOT = pathlib.Path(__file__).resolve().parents[1]
VALID_FIXTURE_DIR = G09_ROOT / "fixtures" / "valid"
sys.path.insert(0, str(G09_ROOT))

import checker  # noqa: E402


def _load_valid_manifest(name: str = "manifest.json") -> dict:
    return json.loads((VALID_FIXTURE_DIR / name).read_text(encoding="utf-8"))


class EvidenceCheckerTests(unittest.TestCase):
    def _copy_fixture(self, tmp: str) -> pathlib.Path:
        dest = pathlib.Path(tmp) / "fixture"
        shutil.copytree(VALID_FIXTURE_DIR, dest)
        return dest

    def _write_manifest(self, directory: pathlib.Path, data: dict, name: str = "manifest.json") -> pathlib.Path:
        path = directory / name
        path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        return path

    def _codes(self, result: checker.CheckResult) -> set[str]:
        return {f.code for f in result.findings}

    # --- Positive test cases ---

    def test_valid_manifest_hil_not_run(self) -> None:
        result = checker.check_manifest(
            VALID_FIXTURE_DIR / "manifest.json",
            artifact_dirs=[VALID_FIXTURE_DIR / "artifacts"],
        )
        self.assertTrue(result.ok, result.findings)
        self.assertEqual(result.checked_inputs, 4)
        self.assertEqual(result.checked_artifacts, 4)
        self.assertEqual(result.hil_boundary_state, "HIL_NOT_RUN")
        self.assertEqual(result.findings, [])

    def test_valid_manifest_hil_pass_with_physical_evidence(self) -> None:
        result = checker.check_manifest(
            VALID_FIXTURE_DIR / "manifest_hil_pass.json",
            artifact_dirs=[
                VALID_FIXTURE_DIR / "artifacts",
                VALID_FIXTURE_DIR / "hil_artifacts",
            ],
        )
        self.assertTrue(result.ok, result.findings)
        self.assertEqual(result.checked_inputs, 5)
        self.assertEqual(result.checked_artifacts, 5)
        self.assertEqual(result.hil_boundary_state, "PASS")
        self.assertEqual(result.findings, [])

    # --- Negative test cases ---

    def test_negative_missing_required_top_field(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            del data["source_commit"]
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            self.assertIn("MISSING_FIELD", self._codes(result))

    def test_negative_missing_required_domain(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            del data["domains"]["lean_proof"]
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            self.assertIn("MISSING_DOMAIN", self._codes(result))

    def test_negative_missing_input_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            (dest / "inputs" / "host_suite_spec.txt").unlink()
            result = checker.check_manifest(dest / "manifest.json")
            self.assertFalse(result.ok)
            self.assertIn("MISSING_FILE", self._codes(result))

    def test_negative_missing_artifact_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            (dest / "artifacts" / "rtl_sim" / "iverilog-q35-r3-sim.log").unlink()
            result = checker.check_manifest(dest / "manifest.json")
            self.assertFalse(result.ok)
            self.assertIn("MISSING_FILE", self._codes(result))

    def test_negative_input_sha256_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            data["domains"]["host"]["inputs"][0]["sha256"] = "0" * 64
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            self.assertIn("SHA256_MISMATCH", self._codes(result))

    def test_negative_artifact_sha256_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            target_file = dest / "artifacts" / "lean_proof" / "lean4-pwm-gate-proof.log"
            # Preserve exact byte length while altering content.
            raw = target_file.read_bytes()
            tampered = raw.replace(b"PASS", b"FAIL")
            self.assertEqual(len(raw), len(tampered))
            target_file.write_bytes(tampered)
            result = checker.check_manifest(dest / "manifest.json")
            self.assertFalse(result.ok)
            self.assertIn("SHA256_MISMATCH", self._codes(result))

    def test_negative_host_cannot_promote_hil_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            host_art = copy.deepcopy(data["domains"]["host"]["artifacts"][0])
            data["hil_boundary_state"] = "PASS"
            data["domains"]["hil"].update({
                "status": "PASS",
                "runner_kind": "github_hosted_linux",
                "artifacts": [host_art],
                "evidence_source_domains": ["host"],
            })
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            codes = self._codes(result)
            self.assertIn("HIL_PROMOTION_FORBIDDEN", codes)
            self.assertIn("FILE_DOMAIN_MISMATCH", codes)
            self.assertIn("SHARED_ARTIFACT_ACROSS_DOMAINS", codes)
            self.assertIn("ARTIFACT_DOMAIN_MISMATCH", codes)

    def test_negative_target_build_cannot_promote_hil_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            tb_art = copy.deepcopy(data["domains"]["target_build"]["artifacts"][0])
            tb_art["domain"] = "hil"
            data["hil_boundary_state"] = "PASS"
            data["domains"]["hil"].update({
                "status": "PASS",
                "runner_kind": "github_hosted_vendor_toolchain",
                "artifacts": [tb_art],
                "evidence_source_domains": ["target_build"],
            })
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            codes = self._codes(result)
            self.assertIn("HIL_PROMOTION_FORBIDDEN", codes)
            self.assertIn("SHARED_ARTIFACT_ACROSS_DOMAINS", codes)
            self.assertIn("ARTIFACT_DOMAIN_MISMATCH", codes)

    def test_negative_surrogate_board_cannot_close_exact_hil(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest("manifest_hil_pass.json")
            data["domains"]["hil"]["hil_hardware"] = {
                "board_id": "EV74H48A",
                "mounted_device": "PIC18F57Q43",
                "exact_device_match": False,
            }
            manifest = self._write_manifest(dest, data, "manifest_hil_pass.json")
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            self.assertIn("HIL_PROMOTION_FORBIDDEN", self._codes(result))

    def test_negative_cross_domain_mix_non_hil(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            data["domains"]["rtl_sim"]["evidence_source_domains"] = ["rtl_sim", "host"]
            shared_art = copy.deepcopy(data["domains"]["rtl_sim"]["artifacts"][0])
            shared_art["domain"] = "lean_proof"
            data["domains"]["lean_proof"]["artifacts"].append(shared_art)
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            codes = self._codes(result)
            self.assertIn("CROSS_DOMAIN_EVIDENCE", codes)
            self.assertIn("SHARED_ARTIFACT_ACROSS_DOMAINS", codes)

    def test_negative_hil_not_run_boundary_violation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            data["hil_boundary_state"] = "PASS"
            data["domains"]["hil"]["runner_kind"] = "physical_hil_bench"
            data["domains"]["hil"]["evidence_source_domains"] = ["hil"]
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            codes = self._codes(result)
            self.assertIn("HIL_BOUNDARY_MISMATCH", codes)
            self.assertIn("HIL_NOT_RUN_VIOLATION", codes)

    def test_negative_invalid_status_values(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            data["domains"]["host"]["status"] = "HIL_NOT_RUN"
            data["domains"]["hil"]["status"] = "OK"
            data["hil_boundary_state"] = "OK"
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            self.assertIn("INVALID_STATUS", self._codes(result))

    def test_negative_forbidden_scope_claim(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            data = _load_valid_manifest()
            data["domains"]["host"]["claimed_scope"] = "physical_hardware_in_the_loop"
            manifest = self._write_manifest(dest, data)
            result = checker.check_manifest(manifest)
            self.assertFalse(result.ok)
            self.assertIn("FORBIDDEN_SCOPE_CLAIM", self._codes(result))

    def test_negative_unknown_artifact_in_dir(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            rogue = dest / "artifacts" / "host" / "unregistered-extra.json"
            rogue.write_text('{"rogue": true}\n', encoding="utf-8")
            result = checker.check_manifest(
                dest / "manifest.json",
                artifact_dirs=[dest / "artifacts"],
            )
            self.assertFalse(result.ok)
            self.assertIn("UNKNOWN_ARTIFACT", self._codes(result))

    def test_negative_tampered_artifact_content_and_domain(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            art = dest / "artifacts" / "host" / "host-smoke-report.json"
            tampered = json.dumps({
                "domain": "hil",
                "suite": "host_portable_semantics",
                "result": "PASS",
                "tests_passed": 42,
                "hil_executed": True,
            }, indent=2) + "\n"
            art.write_text(tampered, encoding="utf-8")
            # Even if someone fails to update sha256 or updates sha256, internal domain mismatch is caught.
            result_hash_stale = checker.check_manifest(dest / "manifest.json")
            self.assertFalse(result_hash_stale.ok)
            self.assertIn("SHA256_MISMATCH", self._codes(result_hash_stale))
            self.assertIn("ARTIFACT_DOMAIN_MISMATCH", self._codes(result_hash_stale))

            # Even if an attacker re-signs sha256/size in the manifest, internal domain mismatch still fails.
            data = _load_valid_manifest()
            raw = art.read_bytes()
            data["domains"]["host"]["artifacts"][0]["size"] = len(raw)
            data["domains"]["host"]["artifacts"][0]["sha256"] = hashlib.sha256(raw).hexdigest()
            manifest = self._write_manifest(dest, data)
            result_resigned = checker.check_manifest(manifest)
            self.assertFalse(result_resigned.ok)
            self.assertIn("ARTIFACT_DOMAIN_MISMATCH", self._codes(result_resigned))

    def test_negative_duplicate_json_key_and_path_traversal(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            dup_path = dest / "dup.json"
            dup_path.write_text('{"schema_version": "1.0.0", "schema_version": "1.0.0"}\n', encoding="utf-8")
            res_dup = checker.check_manifest(dup_path)
            self.assertFalse(res_dup.ok)
            self.assertIn("INVALID_JSON", self._codes(res_dup))

            data = _load_valid_manifest()
            data["domains"]["host"]["inputs"][0]["path"] = "../outside.txt"
            manifest = self._write_manifest(dest, data)
            res_trav = checker.check_manifest(manifest)
            self.assertFalse(res_trav.ok)
            self.assertIn("INVALID_FILE_PATH", self._codes(res_trav))

    def test_cli_exit_codes_pass_and_fail(self) -> None:
        proc_ok = subprocess.run(
            [
                sys.executable,
                str(G09_ROOT / "checker.py"),
                str(VALID_FIXTURE_DIR / "manifest.json"),
                "--artifact-dir",
                str(VALID_FIXTURE_DIR / "artifacts"),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc_ok.returncode, 0, proc_ok.stderr)
        self.assertIn("[G09] PASS", proc_ok.stdout)

        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy_fixture(tmp)
            (dest / "artifacts" / "host" / "rogue.log").write_text("rogue\n", encoding="utf-8")
            proc_fail = subprocess.run(
                [
                    sys.executable,
                    str(G09_ROOT / "checker.py"),
                    str(dest / "manifest.json"),
                    "--artifact-dir",
                    str(dest / "artifacts"),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(proc_fail.returncode, 1)
            self.assertIn("[G09] FAIL", proc_fail.stdout)
            self.assertIn("UNKNOWN_ARTIFACT", proc_fail.stderr)


if __name__ == "__main__":
    unittest.main()
