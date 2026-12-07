#!/usr/bin/env python3
"""Positive and negative unit tests for G04 board documentation inspection validator."""

from __future__ import annotations

import copy
import json
import subprocess
import sys
import unittest
from pathlib import Path

G04_DIR = Path(__file__).resolve().parent
REPO_ROOT = G04_DIR.parents[2]
DATA_DIR = G04_DIR / "data"
SCHEMA_PATH = G04_DIR / "schema" / "board-doc-inspection.schema.json"

sys.path.insert(0, str(G04_DIR))
import validator  # noqa: E402


class TestG04Validator(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.schema = json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))
        cls.board_files = sorted(DATA_DIR.glob("*.json"))
        cls.ak_data = json.loads((DATA_DIR / "ak_ev74h48a_ev80l65a.json").read_text(encoding="utf-8"))
        cls.ck_data = json.loads((DATA_DIR / "ck_ev97u97a.json").read_text(encoding="utf-8"))
        cls.mc_data = json.loads((DATA_DIR / "pic32cm_ev15n46a.json").read_text(encoding="utf-8"))

    # --- Positive cases ---

    def test_all_three_board_records_present_and_pass(self) -> None:
        self.assertEqual(len(self.board_files), 3)
        for bf in self.board_files:
            with self.subTest(board_file=bf.name):
                data = json.loads(bf.read_text(encoding="utf-8"))
                errs = validator.validate_record(data, schema=self.schema, repo_root=REPO_ROOT)
                self.assertEqual(errs, [], f"Unexpected errors in {bf.name}: {errs}")

    def test_cli_exits_zero_on_data_dir(self) -> None:
        proc = subprocess.run(
            [sys.executable, str(G04_DIR / "validator.py"), str(DATA_DIR), "--repo-root", str(REPO_ROOT)],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, f"stderr={proc.stderr}")
        self.assertIn("[PASS] ak-ev74h48a-ev80l65a", proc.stdout)
        self.assertIn("[PASS] ck-ev97u97a", proc.stdout)
        self.assertIn("[PASS] pic32cm-ev15n46a", proc.stdout)

    # --- Negative cases ---

    def test_reject_invalid_status_enum(self) -> None:
        bad = copy.deepcopy(self.ak_data)
        bad["peripherals"]["spi"]["status"] = "usable"
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("peripherals.spi.status" in e or "usable" in e for e in errs), errs)

    def test_reject_missing_required_peripheral(self) -> None:
        bad = copy.deepcopy(self.ck_data)
        del bad["peripherals"]["i2s"]
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("i2s" in e for e in errs), errs)

    def test_reject_undeclared_citation_doc_id(self) -> None:
        bad = copy.deepcopy(self.mc_data)
        bad["peripherals"]["pwm"]["citations"][0]["doc_id"] = "DS99999999Z"
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("undeclared reference" in e for e in errs), errs)

    def test_reject_non_https_citation_url(self) -> None:
        bad = copy.deepcopy(self.ak_data)
        bad["references"][0]["url"] = "http://example.com/insecure.pdf"
        bad["operating_voltage"]["citations"][1]["url"] = "http://example.com/insecure.pdf"
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("https://" in e for e in errs), errs)

    def test_reject_board_voltage_exceeding_mcu_max(self) -> None:
        bad = copy.deepcopy(self.ak_data)
        bad["operating_voltage"]["board_default_v"] = 5.0
        bad["operating_voltage"]["board_selectable_v"] = [3.3, 5.0]
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("outside MCU range" in e for e in errs), errs)

    def test_reject_duplicate_package_pin_assignment(self) -> None:
        bad = copy.deepcopy(self.ck_data)
        bad["pin_mux"]["pins"][1]["package_pin"] = bad["pin_mux"]["pins"][0]["package_pin"]
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("assigned to both" in e for e in errs), errs)

    def test_reject_conflict_referencing_unknown_pin(self) -> None:
        bad = copy.deepcopy(self.mc_data)
        bad["onboard_conflicts"][0]["involved_pins"].append("PB99")
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("PB99" in e and "not declared" in e for e in errs), errs)

    def test_reject_confirmed_usable_with_no_candidate_pins(self) -> None:
        bad = copy.deepcopy(self.mc_data)
        bad["peripherals"]["i2s"]["status"] = "confirmed_usable"
        bad["peripherals"]["i2s"]["candidate_pins"] = []
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("candidate_pins is empty" in e for e in errs), errs)

    def test_reject_confirmed_usable_when_all_candidates_conflicted(self) -> None:
        bad = copy.deepcopy(self.ak_data)
        bad["peripherals"]["i2c"]["status"] = "confirmed_usable"
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("none of candidate_pins" in e for e in errs), errs)

    def test_reject_unconfirmed_peripheral_without_unconfirmed_items(self) -> None:
        bad = copy.deepcopy(self.ck_data)
        bad["peripherals"]["i2s"]["status"] = "unconfirmed"
        bad["peripherals"]["i2s"]["unconfirmed_items"] = []
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("unconfirmed_items is empty" in e for e in errs), errs)

    def test_reject_repo_profile_target_mismatch(self) -> None:
        bad = copy.deepcopy(self.mc_data)
        bad["target_mcu"]["part_number"] = "PIC32CM6408MC00032"
        errs = validator.validate_record(bad, schema=self.schema, repo_root=REPO_ROOT)
        self.assertTrue(any("target_device" in e for e in errs), errs)


if __name__ == "__main__":
    unittest.main(verbosity=2)
