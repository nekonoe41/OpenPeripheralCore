#!/usr/bin/env python3
"""Inspect the exact PIC18F-Q DFP for R3 hardware capability families.

This gate checks that exact-target files in the pack expose the required
peripheral-family tokens and known common SFRs. It does not prove register
semantics or implementation feasibility. It deliberately does not invent CLB placement,
routing or generated configuration values; those remain the official CLB image
gate.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import re
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
AUTHORITY = ROOT / "authority/q35-true-cpu-less-r3.json"

EXACT_SYMBOLS = (
    "PIC18F56Q35",
    "PPSLOCK",
    "PRLOCK",
    "SPI1CON0",
    "SPI1CON1",
    "SPI1CON2",
    "SPI1SDIPPS",
    "SPI1SCKPPS",
    "SPI1SSPPS",
    "DMASELECT",
    "DMAnCON0",
    "DMAnCON1",
    "DMAnSSA",
    "DMAnDSA",
    "DMAnSIRQ",
    "ADACTPPS",
    "ADACT",
    "ADRES",
    "PWM1CON",
    "PWM1S1P1H",
    "RF4PPS",
    "LATD",
)

CAPABILITY_FAMILIES: dict[str, tuple[str, ...]] = {
    "configurable_logic_block": (r"\bCLB\b", r"CLBIN", r"CLBOUT"),
    "universal_timer": (r"UTMR|UNIVERSAL TIMER|\bTU[12]",),
    "signal_routing": (r"SIGNAL ROUTING|SRPORT|CLB.*SOFTWARE INPUT",),
    "dma": (r"DMASELECT", r"DMAnCON0"),
    "adc_trigger": (r"ADACTPPS", r"ADRES"),
    "pwm": (r"PWM1CON", r"PWM1S1P1H"),
    "spi_client": (r"SPI1CON2", r"SPI1SSPPS"),
}

TEXT_SUFFIXES = {
    ".h", ".inc", ".atdf", ".xml", ".pic", ".pdsc", ".txt", ".html"
}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--atpack", type=pathlib.Path, required=True)
    parser.add_argument("--output", type=pathlib.Path)
    args = parser.parse_args()

    authority = json.loads(AUTHORITY.read_text(encoding="utf-8"))
    if authority.get("target") != "PIC18F56Q35":
        raise SystemExit("R3 authority target mismatch")
    if authority.get("physical_hil") != "HIL_NOT_RUN":
        raise SystemExit("R3 DFP gate cannot close physical HIL")
    if authority.get("silicon_constraints", {}).get("a0_erratum", {}).get(
        "clb_direct_sdi1_input"
    ) != "FORBIDDEN":
        raise SystemExit("A0 direct SDI1 prohibition is not authoritative")

    exact_found = {symbol: False for symbol in EXACT_SYMBOLS}
    family_found = {name: [False] * len(patterns) for name, patterns in CAPABILITY_FAMILIES.items()}
    clb_tokens: set[str] = set()
    utmr_tokens: set[str] = set()
    scanned_files: list[str] = []

    with zipfile.ZipFile(args.atpack) as archive:
        bad = archive.testzip()
        if bad is not None:
            raise SystemExit(f"DFP ZIP CRC failure: {bad}")

        for info in archive.infolist():
            path = pathlib.PurePosixPath(info.filename)
            # A family pack contains many MCUs. Tokens from a neighboring MCU,
            # or from package-wide metadata, cannot establish Q35 capability.
            if path.suffix.lower() not in TEXT_SUFFIXES or \
                    path.stem.lower() != "pic18f56q35":
                continue
            text = archive.read(info).decode("utf-8", errors="ignore")
            scanned_files.append(info.filename)

            for symbol in exact_found:
                if not exact_found[symbol] and symbol in text:
                    exact_found[symbol] = True

            for family, patterns in CAPABILITY_FAMILIES.items():
                for index, pattern in enumerate(patterns):
                    if not family_found[family][index] and re.search(
                        pattern, text, re.I | re.M
                    ):
                        family_found[family][index] = True

            if "PIC18F56Q35" in text or "pic18f56q35" in info.filename.lower():
                clb_tokens.update(
                    token
                    for token in re.findall(r"\bCLB[A-Z0-9_]{1,40}\b", text)
                    if len(token) <= 44
                )
                utmr_tokens.update(
                    token
                    for token in re.findall(
                        r"\b(?:UTMR|TU)[A-Z0-9_]{1,40}\b", text
                    )
                    if len(token) <= 44
                )

    missing_symbols = [name for name, present in exact_found.items() if not present]
    missing_families = [
        name for name, parts in family_found.items() if not all(parts)
    ]

    for symbol, present in exact_found.items():
        print(("PASS" if present else "FAIL"), "- DFP symbol", symbol)
    for family, parts in family_found.items():
        present = all(parts)
        print(("PASS" if present else "FAIL"), "- DFP capability family", family)

    evidence = {
        "schema_version": 1,
        "gate": "Q35_TRUE_CPU_LESS_R3_EXACT_DFP_CAPABILITY",
        "target": "PIC18F56Q35",
        "physical_hil": "HIL_NOT_RUN",
        "scanned_text_files": len(scanned_files),
        "scanned_exact_device_files": sorted(scanned_files),
        "exact_symbols": exact_found,
        "capability_families": {
            name: {
                "patterns": list(CAPABILITY_FAMILIES[name]),
                "pattern_matches": parts,
                "present": all(parts),
            }
            for name, parts in family_found.items()
        },
        "discovered_clb_tokens": sorted(clb_tokens)[:256],
        "discovered_utmr_tokens": sorted(utmr_tokens)[:256],
        "routing_authority": "NOT_PROVEN_BY_TOKEN_SCAN_REQUIRES_OFFICIAL_GENERATED_IMAGE",
        "missing_symbols": missing_symbols,
        "missing_capability_families": missing_families,
    }
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(
            json.dumps(evidence, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )

    if missing_symbols or missing_families:
        details = []
        if missing_symbols:
            details.append("symbols=" + ",".join(missing_symbols))
        if missing_families:
            details.append("families=" + ",".join(missing_families))
        raise SystemExit("exact DFP capability gate failed: " + " ".join(details))

    print(
        "Q35 true CPU-less R3 exact DFP capability: PASS "
        f"({len(EXACT_SYMBOLS)} exact symbols, {len(CAPABILITY_FAMILIES)} families)"
    )


if __name__ == "__main__":
    main()
