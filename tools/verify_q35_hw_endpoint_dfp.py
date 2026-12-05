#!/usr/bin/env python3
"""Verify exact PIC18F-Q DFP symbols plus reviewed Q35 selector authority."""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
AUTHORITY = ROOT / "authority/q35-hw-endpoint-selectors.json"
TEXT_SUFFIXES = {".atdf", ".h", ".inc", ".xml", ".pdsc", ".pic"}
EXACT_DATASHEET_NUMBER = "DS40002671A"
EXACT_DATASHEET_GUID = "GUID-0C48BD90-048C-4F4F-9800-5D5269497C89-en-US-3"
EXACT_PDF_SHA256 = "76d5f16d818098f4ca74d2e015e81058ca12694b803284c6df8353d94b8efdd2"
EXACT_PWM_LDS_PAGE = 552

REQUIRED_SYMBOLS = (
    "PIC18F56Q35", "SPI1RXB", "SPI1CON0", "SPI1CON1", "SPI1CON2",
    "SPI1SDIPPS", "SPI1SCKPPS", "SPI1SSPPS", "SPI1INTF", "DMASELECT",
    "DMAnCON0", "DMAnCON1", "DMAnSSA", "DMAnDSA", "DMAnSIRQ", "PRLOCK",
    "DMA1PR", "DMA2PR", "DMA3PR", "DMA4PR", "MAINPR", "ISRPR", "PPSLOCK",
    "PIR3", "PIR4", "LATD", "PWM1CON", "PWM1LDS", "PWM1S1P1H", "PWM1PRH",
    "PWM1CLK", "RF4PPS", "ADPCH", "ADACT", "ADACTPPS", "ADCON0",
    "ANSELF", "CPUDOZE",
)

# Reviewed oracle: exact DS40002671A PDF page 552 plus exact device tables.
# In particular PWMxLDS is LDS[3:0]: 0x0B=DMA1 DCNT, 0x0C=DMA2 DCNT,
# 0x0D=ZCD1_OUT and 0x0E=Reserved. There is no DMA3 PWM load selector.
PUBLISHED_SELECTORS = {
    "dma1_destination_count": 0x19,
    "spi1_receive": 0x34,
    "pwm1_autoload_dma1_destination_count": 0x0B,
    "pwm1_autoload_dma2_destination_count": 0x0C,
    "pwm1_lds_zcd1_out": 0x0D,
    "pwm1_lds_reserved": 0x0E,
    "pwm1_s1p1_pps_rf4": 0x0E,
    "adc_trigger_adactpps": 0x01,
    "spi1_sdi_pps_rb0": 0x08,
    "spi1_sck_pps_rb2": 0x0A,
    "spi1_ss_pps_ra7": 0x07,
    "adc_rf0_anf0": 0x28,
}


def parse_integer(value: str) -> int | None:
    rendered = value.strip()
    try:
        return int(rendered, 0)
    except ValueError:
        match = re.fullmatch(r"([0-9A-Fa-f]+)h", rendered)
        return int(match.group(1), 16) if match else None


def load_authority() -> dict[str, object]:
    authority = json.loads(AUTHORITY.read_text(encoding="utf-8"))
    if authority.get("target") != "PIC18F56Q35":
        raise SystemExit("selector authority target mismatch")
    if authority.get("implementation_version") != "2.3.0":
        raise SystemExit("selector authority implementation version mismatch")
    if authority.get("physical_hil") != "HIL_NOT_RUN":
        raise SystemExit("selector authority must keep physical HIL open")

    sources = authority.get("authority")
    if not isinstance(sources, list):
        raise SystemExit("selector authority missing sources")
    online = [
        item for item in sources
        if isinstance(item, dict) and item.get("kind") == "exact_device_online_data_sheet"
    ]
    pdf = [
        item for item in sources
        if isinstance(item, dict) and item.get("kind") == "exact_device_pdf_data_sheet"
    ]
    if len(online) != 1 or len(pdf) != 1:
        raise SystemExit("selector authority requires one exact online and one exact PDF data sheet")
    if online[0].get("document_number") != EXACT_DATASHEET_NUMBER or \
       EXACT_DATASHEET_GUID not in str(online[0].get("url", "")):
        raise SystemExit("selector authority online data-sheet mismatch")
    if pdf[0].get("document_number") != EXACT_DATASHEET_NUMBER or \
       pdf[0].get("sha256") != EXACT_PDF_SHA256 or \
       pdf[0].get("pwmlds_page") != EXACT_PWM_LDS_PAGE:
        raise SystemExit("selector authority exact PDF receipt mismatch")
    return authority


def expected_selector(authority: dict[str, object], key: str) -> int:
    selectors = authority.get("selectors")
    if not isinstance(selectors, dict):
        raise SystemExit("selector authority missing selectors")
    entry = selectors.get(key)
    if not isinstance(entry, dict) or not isinstance(entry.get("value"), str):
        raise SystemExit(f"selector authority missing value: {key}")
    value = parse_integer(entry["value"])
    if value is None:
        raise SystemExit(f"invalid selector value: {key}")
    return value


def verify_dfp_symbols(atpack: pathlib.Path) -> dict[str, bool]:
    found = {symbol: False for symbol in REQUIRED_SYMBOLS}
    with zipfile.ZipFile(atpack) as archive:
        bad = archive.testzip()
        if bad is not None:
            raise SystemExit(f"DFP ZIP CRC failure: {bad}")
        for info in archive.infolist():
            if pathlib.PurePosixPath(info.filename).suffix.lower() not in TEXT_SUFFIXES:
                continue
            if all(found.values()):
                break
            text = archive.read(info).decode("utf-8", errors="ignore")
            for symbol, present in found.items():
                if not present and symbol in text:
                    found[symbol] = True
    return found


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--atpack", type=pathlib.Path, required=True)
    args = parser.parse_args()
    authority = load_authority()

    found = verify_dfp_symbols(args.atpack)
    missing_symbols = [symbol for symbol, present in found.items() if not present]
    for symbol in REQUIRED_SYMBOLS:
        print(("PASS" if found[symbol] else "FAIL"), "- DFP symbol", symbol)

    selector_failures: list[str] = []
    for key, published in PUBLISHED_SELECTORS.items():
        expected = expected_selector(authority, key)
        passed = expected == published
        print(("PASS" if passed else "FAIL"), "- selector authority", key,
              f"authority=0x{expected:02X}", f"reviewed=0x{published:02X}")
        if not passed:
            selector_failures.append(key)

    if missing_symbols or selector_failures:
        details: list[str] = []
        if missing_symbols:
            details.append("symbols=" + ",".join(missing_symbols))
        if selector_failures:
            details.append("selectors=" + ",".join(selector_failures))
        raise SystemExit("exact Q35 authority failure: " + "; ".join(details))

    print("Exact PIC18F-Q authority: PASS "
          f"({len(REQUIRED_SYMBOLS)} DFP symbols, {len(PUBLISHED_SELECTORS)} selector values)")


if __name__ == "__main__":
    main()
