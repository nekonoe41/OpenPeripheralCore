# G04: Multi-Board Documentation Inspection Package (P0)

Independent documentation-inspection package for `OpenPeripheralCore` based on commit `6b85fc881be6e0ef342c7c45079e2e3eb599ad07` (inspected 2026-12-07).

## Scope

Covers three Microchip evaluation board configurations using only publicly downloadable Microchip documentation (User Guides, Information Sheets, Family Data Sheets) and the read-only repository board profile where present:

1. **AK (`data/ak_ev74h48a_ev80l65a.json`)**: `EV74H48A` (dsPIC33 Curiosity Platform Development Board, `DS70005562D`) + `EV80L65A` (dsPIC33AK512MPS512 General Purpose DIM, `DS70005563A`), MCU `dsPIC33AK512MPS512` (`DS70005591D`).
2. **CK (`data/ck_ev97u97a.json`)**: `EV97U97A` (dsPIC33C Touch-CAN-LIN Curiosity Development Board, `DS70005531B`), MCU `dsPIC33CK1024MP710` (`DS70005496D`).
3. **PIC32CM (`data/pic32cm_ev15n46a.json`)**: `EV15N46A` (PIC32CM MC00 Curiosity Pro Evaluation Kit, `DS70005440A`), MCU `PIC32CM1216MC00048` (`DS60001638E`), cross-checked read-only against `boards/profiles/pic32cm1216mc00048-curiosity-pro-ev15n46a.json`.

## Status Taxonomy

- `confirmed_usable`: Verified usable from official documentation with at least one unconflicted candidate pin/path.
- `confirmed_conflict_or_restricted`: Supported only with documented sharing/contention/isolation requirements, or explicitly unsupported in hardware (e.g., I2S on `PIC32CM1216MC00048`).
- `unconfirmed`: Not verifiable from publicly accessible documentation or requires physical hardware measurement (never guessed).

## Reproduction Commands

```bash
python3 contrib/gemini/G04/validator.py contrib/gemini/G04/data --repo-root .
python3 -m unittest discover -s contrib/gemini/G04 -p "test_*.py" -v
python3 -m py_compile contrib/gemini/G04/validator.py contrib/gemini/G04/test_validator.py
```

## Source Attribution & License Notice

- All structured specifications cite Microchip Technology Inc. official public documentation (`DS70005562D`, `DS70005563A`, `DS70005591D`, `DS70005531B`, `DS70005496D`, `DS70005440A`, `DS60001638E`). Per Microchip's Legal Notice in each document, manufacturer documentation is © Microchip Technology Inc. and its subsidiaries and may be used only with Microchip products.
- Original code, schema, and structured inspection records in `contrib/gemini/G04/` are contributed under the repository's Apache-2.0 license.
