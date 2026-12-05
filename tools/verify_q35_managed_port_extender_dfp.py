#!/usr/bin/env python3
"""Verify exact PIC18F56Q35 DFP symbols required by managed Port Extender."""
from __future__ import annotations

import argparse
import json
import pathlib
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
AUTHORITY = ROOT / "authority/q35-managed-port-extender.json"

REQUIRED_SYMBOLS = (
    "PIC18F56Q35",
    "SPI1RXB", "SPI1TXB", "SPI1CON0", "SPI1CON1", "SPI1CON2",
    "SPI1SDIPPS", "SPI1SCKPPS", "SPI1SSPPS", "RB1PPS",
    "SPI1INTE", "SPI1INTF", "EOSIF", "RXOIF", "TXUIF",
    "DMASELECT", "DMAnCON0", "DMAnCON1", "DMAnSSA", "DMAnDSA",
    "DMAnSSZ", "DMAnDSZ", "DMAnDCNT", "DMAnSIRQ",
    "DMA1DCNTIF", "DMA1PR", "DMA2PR", "DMA3PR", "DMA4PR",
    "PRLOCK", "PPSLOCK", "MAINPR", "ISRPR",
    "T0CON0", "T0CON1", "TMR0H", "TMR0L", "TMR0IE", "TMR0IF",
    "ADACTPPS", "ADACT", "ADRES", "ADIF",
    "PWM1CON", "PWM1S1P1H", "RF4PPS", "LATD", "PORTD",
)

EXPECTED_SELECTORS = {
    "spi1_sdi_pps_rb0": "0x08",
    "spi1_sck_pps_rb2": "0x0A",
    "spi1_ss_pps_ra7": "0x07",
    "spi1_sdo_pps_rb1": "0x1B",
    "pwm1_s1p1_pps_rf4": "0x0E",
    "adc_rf0_anf0": "0x28",
    "dma_spi1_rx": "0x34",
    "dma_spi1_tx": "0x35",
}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--atpack", type=pathlib.Path, required=True)
    args = parser.parse_args()

    authority = json.loads(AUTHORITY.read_text(encoding="utf-8"))
    if authority.get("target") != "PIC18F56Q35":
        raise SystemExit("authority target mismatch")
    selectors = authority.get("selectors", {})
    for key, expected in EXPECTED_SELECTORS.items():
        entry = selectors.get(key)
        if not isinstance(entry, dict) or entry.get("value") != expected:
            raise SystemExit(f"selector mismatch: {key}")

    found = {symbol: False for symbol in REQUIRED_SYMBOLS}
    suffixes = {".h", ".inc", ".ini", ".atdf", ".xml", ".pic", ".pdsc"}
    with zipfile.ZipFile(args.atpack) as archive:
        bad = archive.testzip()
        if bad is not None:
            raise SystemExit(f"DFP ZIP CRC failure: {bad}")
        for info in archive.infolist():
            if pathlib.PurePosixPath(info.filename).suffix.lower() not in suffixes:
                continue
            text = archive.read(info).decode("utf-8", errors="ignore")
            for symbol in found:
                if not found[symbol] and symbol in text:
                    found[symbol] = True

    missing = [symbol for symbol, present in found.items() if not present]
    for symbol in REQUIRED_SYMBOLS:
        print(("PASS" if found[symbol] else "FAIL"), "- DFP symbol", symbol)
    if missing:
        raise SystemExit("missing exact DFP symbols: " + ", ".join(missing))

    print(f"Q35 managed exact DFP: PASS ({len(REQUIRED_SYMBOLS)} symbols, "
          f"{len(EXPECTED_SELECTORS)} reviewed selectors)")


if __name__ == "__main__":
    main()
