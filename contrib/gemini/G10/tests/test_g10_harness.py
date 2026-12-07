#!/usr/bin/env python3
"""Unit tests for OpenPeripheralCore G10 communication comparison harness."""

from __future__ import annotations

import json
import subprocess
import sys
import unittest
from pathlib import Path

G10_DIR = Path(__file__).resolve().parent.parent
FIXTURES = G10_DIR / "fixtures"
SPECS_PATH = G10_DIR / "specs" / "public_references.json"
RUNNER_PATH = G10_DIR / "runner.py"

if str(G10_DIR) not in sys.path:
    sys.path.insert(0, str(G10_DIR))

import runner  # noqa: E402


class TestG10Harness(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        with SPECS_PATH.open("r", encoding="utf-8") as fh:
            cls.public_specs = json.load(fh)

    def _reason_codes(self, report: dict) -> set[str]:
        return {item["code"] for item in report["blocking_reasons"]}

    def test_positive_same_condition_round_trip_synthetic(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "lan9253_ethercat_12ax_1khz_rt.jsonl",
            ],
            public_specs=self.public_specs,
        )
        # Same conditions -> aggregation succeeds, but ranking MUST be blocked for synthetic_fixture
        self.assertEqual(report["comparability_status"], "COMPARABLE_AGGREGATION_ONLY")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertEqual(report["ranking"], [])
        self.assertFalse(report["hardware_benchmark_valid"])
        self.assertIn("UNMEASURED_OR_SYNTHETIC_DATA", self._reason_codes(report))

        # Direction separation
        self.assertEqual(len(report["by_direction"]["round_trip"]), 2)
        self.assertEqual(len(report["by_direction"]["one_way"]), 0)

        # Verify exact statistics on ODRI round-trip fixture
        odri = next(
            r for r in report["by_direction"]["round_trip"] if r["run_id"] == "odri_raw_eth_12ax_1khz_rt"
        )
        self.assertEqual(odri["data_provenance"], "synthetic_fixture")
        self.assertFalse(odri["hardware_measured"])

        host_lat = odri["metrics"]["segments"]["host"]["latency_us"]
        bus_lat = odri["metrics"]["segments"]["bus"]["latency_us"]
        mcu_lat = odri["metrics"]["segments"]["mcu"]["latency_us"]
        e2e_lat = odri["metrics"]["end_to_end"]["latency_us"]
        e2e_jit = odri["metrics"]["end_to_end"]["jitter_us"]

        # Expected values verified independently from fixture data
        self.assertEqual(host_lat["count"], 20)
        self.assertAlmostEqual(host_lat["mean"], 47.05, places=6)
        self.assertAlmostEqual(host_lat["distribution"]["p50"], 46.25, places=6)
        self.assertAlmostEqual(host_lat["max_observed"], 56.0, places=6)

        self.assertAlmostEqual(bus_lat["mean"], 83.55, places=6)
        self.assertAlmostEqual(bus_lat["distribution"]["p50"], 83.0, places=6)
        self.assertAlmostEqual(bus_lat["max_observed"], 92.0, places=6)

        self.assertAlmostEqual(mcu_lat["mean"], 64.25, places=6)
        self.assertAlmostEqual(mcu_lat["distribution"]["p50"], 63.75, places=6)
        self.assertAlmostEqual(mcu_lat["max_observed"], 72.0, places=6)

        # End-to-end mean equals sum of segment means
        self.assertAlmostEqual(
            e2e_lat["mean"],
            host_lat["mean"] + bus_lat["mean"] + mcu_lat["mean"],
            places=6,
        )
        self.assertAlmostEqual(e2e_lat["mean"], 194.85, places=6)
        self.assertAlmostEqual(e2e_lat["max_observed"], 220.0, places=6)
        self.assertGreater(e2e_lat["max_observed"], e2e_lat["distribution"]["p99"])
        self.assertGreater(e2e_lat["distribution"]["p99"], e2e_lat["distribution"]["p95"])
        self.assertEqual(e2e_jit["count"], 19)
        self.assertAlmostEqual(e2e_jit["max_observed"], 29.0, places=6)

        # Public references attached
        self.assertIn("odri_raw_ethernet", report["public_references"])
        self.assertIn("lan9253_ethercat", report["public_references"])

    def test_positive_same_condition_one_way_synthetic(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_ow.jsonl",
                FIXTURES / "lan9253_ethercat_12ax_1khz_ow.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "COMPARABLE_AGGREGATION_ONLY")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertEqual(len(report["by_direction"]["one_way"]), 2)
        self.assertEqual(len(report["by_direction"]["round_trip"]), 0)

        lan = next(
            r for r in report["by_direction"]["one_way"] if r["run_id"] == "lan9253_ethercat_12ax_1khz_ow"
        )
        self.assertEqual(lan["metrics"]["end_to_end"]["latency_us"]["count"], 20)
        self.assertAlmostEqual(lan["metrics"]["end_to_end"]["latency_us"]["mean"], 45.71, places=6)
        self.assertAlmostEqual(lan["metrics"]["end_to_end"]["latency_us"]["max_observed"], 51.5, places=6)

    def test_negative_span_mismatch(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "neg_span_mismatch.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "INCOMPARABLE")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertEqual(report["ranking"], [])
        self.assertIn("SPAN_MISMATCH", self._reason_codes(report))

    def test_negative_axis_count_mismatch(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "neg_axis_mismatch.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "INCOMPARABLE")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertIn("AXIS_COUNT_MISMATCH", self._reason_codes(report))

    def test_negative_update_period_mismatch(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "neg_period_mismatch.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "INCOMPARABLE")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertIn("UPDATE_PERIOD_MISMATCH", self._reason_codes(report))

    def test_negative_mixed_direction_within_run(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "neg_mixed_direction.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "INCOMPARABLE")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertIn("DIRECTION_MIXED", self._reason_codes(report))
        bad_run = next(r for r in report["runs"] if r["run_id"] == "neg_mixed_direction")
        self.assertEqual(bad_run["aggregation_status"], "REJECTED")

    def test_negative_mixed_direction_across_runs(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "odri_raw_eth_12ax_1khz_ow.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "INCOMPARABLE")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertIn("DIRECTION_MIXED", self._reason_codes(report))

    def test_negative_missing_samples(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "neg_missing_samples.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "INCOMPARABLE")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        self.assertIn("MISSING_SAMPLES", self._reason_codes(report))
        bad_run = next(r for r in report["runs"] if r["run_id"] == "neg_missing_samples")
        self.assertEqual(bad_run["aggregation_status"], "REJECTED")

    def test_negative_unmeasured_data_blocks_ranking(self) -> None:
        report = runner.compare_traces(
            [
                FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl",
                FIXTURES / "neg_unmeasured_spec_only.jsonl",
            ],
            public_specs=self.public_specs,
        )
        self.assertEqual(report["comparability_status"], "INCOMPARABLE")
        self.assertEqual(report["ranking_status"], "COMPARISON_BLOCKED")
        self.assertIsNone(report["winner"])
        codes = self._reason_codes(report)
        self.assertIn("UNMEASURED_OR_EMPTY", codes)
        self.assertIn("UNMEASURED_OR_SYNTHETIC_DATA", codes)

    def test_cli_exit_codes_and_markdown(self) -> None:
        # 1. Same-condition synthetic fixtures: exit 0 without --require-ranked, exit 3 with --require-ranked
        proc_ok = subprocess.run(
            [
                sys.executable,
                str(RUNNER_PATH),
                "--inputs",
                str(FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl"),
                str(FIXTURES / "lan9253_ethercat_12ax_1khz_rt.jsonl"),
                "--format",
                "markdown",
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc_ok.returncode, 0, msg=proc_ok.stderr)
        self.assertIn("COMPARISON_BLOCKED", proc_ok.stdout)
        self.assertIn("synthetic_fixture", proc_ok.stdout)

        proc_req_ranked = subprocess.run(
            [
                sys.executable,
                str(RUNNER_PATH),
                "--inputs",
                str(FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl"),
                str(FIXTURES / "lan9253_ethercat_12ax_1khz_rt.jsonl"),
                "--require-ranked",
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc_req_ranked.returncode, 3)

        # 2. Incomparable inputs with --strict-comparable -> exit 2
        proc_incomp = subprocess.run(
            [
                sys.executable,
                str(RUNNER_PATH),
                "--inputs",
                str(FIXTURES / "odri_raw_eth_12ax_1khz_rt.jsonl"),
                str(FIXTURES / "neg_axis_mismatch.jsonl"),
                "--strict-comparable",
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc_incomp.returncode, 2)
        parsed = json.loads(proc_incomp.stdout)
        self.assertEqual(parsed["comparability_status"], "INCOMPARABLE")
        self.assertEqual(parsed["ranking_status"], "COMPARISON_BLOCKED")


if __name__ == "__main__":
    unittest.main(verbosity=2)
