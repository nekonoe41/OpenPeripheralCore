# G10: Independent Communication Comparison Harness (P1)

`contrib/gemini/G10/` is a standalone, dependency-free (Python 3 standard library only) communication latency and jitter comparison harness for OpenPeripheralCore. It operates independently of G03 using synthetic fixtures (`data_provenance: "synthetic_fixture"`) and exposes a clean JSONL/JSON schema (`g10.comm_trace.v1`) so future hardware loggers can connect by matching the data format only.

## Design Guarantees

1. **Strict Axis Separation**:
   - **Direction**: `one_way` and `round_trip` are never merged; outputs are partitioned under `by_direction.one_way` and `by_direction.round_trip`.
   - **Segments**: `host`, `bus`, and `mcu` are aggregated separately (with `end_to_end` reported in its own block).
   - **Statistics**: `mean`, `distribution` (`min_observed`, `p25`, `p50`, `p75`, `p95`, `p99`, `iqr`, `std`), and `max_observed` are kept distinct for both `latency_us` and adjacent-sample `jitter_us`.
2. **Fail-Closed Comparability Guardrails**:
   - Mismatched `measurement_span`, `axis_count`, `update_period_us`, or `direction` (within a run or across runs) and missing/corrupt samples yield `comparability_status: "INCOMPARABLE"` and `ranking_status: "COMPARISON_BLOCKED"` (`winner: null`, `ranking: []`).
   - Non-hardware-measured data (`synthetic_fixture`, `unmeasured`, `spec_estimate`) **never** produces a `winner` or `ranking`; it always emits `ranking_status: "COMPARISON_BLOCKED"` and `hardware_benchmark_valid: false`.

## Public Specification References & Licenses

- **OpenPeripheralCore**: Apache License 2.0 (base SHA `6b85fc881be6e0ef342c7c45079e2e3eb599ad07`).
- **ODRI Master Board (Raw Ethernet)**:
  - https://github.com/open-dynamic-robot-initiative/master-board (BSD-2-Clause)
  - https://github.com/open-dynamic-robot-initiative/master-board/blob/master/sdk/master_board_sdk/README.md
  - https://open-dynamic-robot-initiative.github.io/
- **Microchip LAN9253 EtherCAT SubDevice Controller**:
  - https://www.microchip.com/en-us/product/lan9253
  - https://ww1.microchip.com/downloads/aemDocuments/documents/UNG/ProductDocuments/DataSheets/LAN9253-Data-Sheet-DS00003421.pdf (Proprietary datasheet; specification facts referenced only)
  - https://www.ethercat.org/download/documents/ESC_Overview.pdf

## Usage

```bash
# Run comparison on same-condition synthetic round-trip fixtures (JSON)
python3 contrib/gemini/G10/runner.py \
  --inputs contrib/gemini/G10/fixtures/odri_raw_eth_12ax_1khz_rt.jsonl \
           contrib/gemini/G10/fixtures/lan9253_ethercat_12ax_1khz_rt.jsonl

# Render Markdown summary
python3 contrib/gemini/G10/runner.py \
  --inputs contrib/gemini/G10/fixtures/odri_raw_eth_12ax_1khz_rt.jsonl \
           contrib/gemini/G10/fixtures/lan9253_ethercat_12ax_1khz_rt.jsonl \
  --format markdown

# Run full positive + negative test suite
python3 -m unittest discover -s contrib/gemini/G10/tests -v
```

## Unverified Scope

- Physical NIC / RT-Linux kernel driver timing, physical Ethernet/EtherCAT cabling and switch/PHY latency, physical Microchip LAN9253 ESC + SPI/HBI bus timing, and physical MCU (e.g., dsPIC33AK / ESP32) ISR/PDO execution remain **unmeasured** (`HIL_NOT_RUN`).
- All included traces are explicitly labeled `data_provenance: "synthetic_fixture"` or `"unmeasured"` and must not be interpreted as hardware benchmark results.
