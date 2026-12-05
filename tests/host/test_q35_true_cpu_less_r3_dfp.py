#!/usr/bin/env python3
"""Synthetic fixtures test device isolation, not vendor-device capability."""
from __future__ import annotations

import json
import pathlib
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
VERIFIER = ROOT / "tools/verify_q35_true_cpu_less_r3_dfp.py"

# Deliberately synthetic text: no vendor header is bundled in this test.
TOKENS = """PIC18F56Q35 PPSLOCK PRLOCK SPI1CON0 SPI1CON1 SPI1CON2
SPI1SDIPPS SPI1SCKPPS SPI1SSPPS DMASELECT DMAnCON0 DMAnCON1 DMAnSSA
DMAnDSA DMAnSIRQ ADACTPPS ADACT ADRES PWM1CON PWM1S1P1H RF4PPS LATD
CLB CLBIN CLBOUT UTMR SRPORT
"""


class ExactDeviceIsolationTests(unittest.TestCase):
    def run_probe(self, files: dict[str, str]) -> tuple[subprocess.CompletedProcess[str], dict]:
        with tempfile.TemporaryDirectory() as directory:
            base = pathlib.Path(directory)
            pack = base / "synthetic.atpack"
            evidence = base / "evidence.json"
            with zipfile.ZipFile(pack, "w") as archive:
                for name, content in files.items():
                    archive.writestr(name, content)
            result = subprocess.run(
                [sys.executable, str(VERIFIER), "--atpack", str(pack),
                 "--output", str(evidence)],
                cwd=ROOT, capture_output=True, text=True, check=False,
            )
            return result, json.loads(evidence.read_text(encoding="utf-8"))

    def test_exact_device_file_is_used(self) -> None:
        result, evidence = self.run_probe({
            "xc8/pic/include/proc/pic18f56q35.h": TOKENS,
            "Microchip.PIC18F-Q_DFP.pdsc": "family-wide metadata",
            "edc/PIC18F57Q43.PIC": "unrelated device",
        })
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(evidence["scanned_exact_device_files"],
                         ["xc8/pic/include/proc/pic18f56q35.h"])
        self.assertEqual(evidence["physical_hil"], "HIL_NOT_RUN")

    def test_other_device_and_metadata_cannot_supply_capability(self) -> None:
        result, evidence = self.run_probe({
            "edc/PIC18F57Q43.PIC": TOKENS,
            "Microchip.PIC18F-Q_DFP.pdsc": TOKENS,
        })
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(evidence["scanned_exact_device_files"], [])
        self.assertIn("configurable_logic_block", evidence["missing_capability_families"])

    def test_missing_exact_capability_cannot_be_borrowed(self) -> None:
        exact = TOKENS.replace("CLB CLBIN CLBOUT", "")
        result, evidence = self.run_probe({
            "xc8/pic/include/proc/pic18f56q35.h": exact,
            "edc/PIC18F57Q43.PIC": TOKENS,
        })
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("configurable_logic_block", evidence["missing_capability_families"])

    def test_nearby_filename_cannot_match_exact_device(self) -> None:
        result, evidence = self.run_probe({"edc/PIC18F56Q350.PIC": TOKENS})
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(evidence["scanned_exact_device_files"], [])


if __name__ == "__main__":
    unittest.main(verbosity=2)
