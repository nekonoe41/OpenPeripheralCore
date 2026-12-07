# Experimental contribution lab (G01–G10)

These are independent review and replay packages, not production integrations.
The target baseline is public OpenPeripheralCore at
[`6b85fc8`](https://github.com/nekonoe41/OpenPeripheralCore/tree/6b85fc881be6e0ef342c7c45079e2e3eb599ad07).
The private development tree can differ from this baseline. To reproduce results
that consume project sources, use that exact public checkout and overlay only
the relevant `contrib/gemini/Gxx` directory. Tests were run on Linux from the
public source snapshot; no hardware was accessed or programmed.

| Package | Independently checked | Remaining boundary |
| --- | --- | --- |
| [G01 LeRobot axis](G01/README.md) | Package installed in an isolated environment; 8 tests | Fallback shim and synthetic plant only; real LeRobot record/replay and the existing C controller are not integrated |
| [G02 FOC oracle](G02/REPORT.md) | Fixed inverse-Clarke beta gain; independent math/oracle, host sanitizers and exact AK512 firmware link passed on 3640 | New ELF is not certified by the earlier pinned Lean proof; no HIL |
| [G03 ODRI SDK](G03/README.md) | Pinned upstream source archive linked directly; 95 assertions and no socket/NIC symbols | Offline transport only; command-loss rollover is outside this test scope |
| [G04 board evidence](G04/README.md) | 3 board data files validated; 13 unit tests | Documentation screening, not electrically verified pin assignments or a new board support guarantee |
| [G05 capture](G05/README.md) | 6 host tests, including CSV/VCD goldens | No physical sampling rate or MCU timing result |
| [G06 migration oracles](G06/README.md) | All 12 historical mismatches fixed; 94 STM32, 54 CMSIS and 15 differential assertions passed on 3640 | Only the documented compatibility subset, not complete STM32/CMSIS or HIL |
| [G07 Q35 area](G07/README.md) | 3640: 126 LUT / 99 FF engine with pinned Yosys 0.33 area mapping; 33,783 engine / 16,070 raw-SPI top comparisons | 128 generic engine threshold met in this mapping only; oversampling top lower bound 152, device fit and HIL unverified |
| [G08 Lean audit](G08/AUDIT_REPORT.md) | Static audit: 3 pass, 2 warnings, 1 skip; 10 unit tests | This integration check did not rerun Lean 4.36.0 or reconstruct vendor ELFs; contributor results are labeled in the package report |
| [G09 evidence checker](G09/README.md) | 19 unit tests | Synthetic fixtures, including HIL PASS examples. Hashes and metadata are not lab attestation |
| [G10 communications comparison](G10/README.md) | 10 synthetic tests; ranking stays blocked for synthetic traces | No measured ODRI/EtherCAT/ARITA ranking |

The G06 historical failing-vector executable now passes all 12 as regression cases; exit 1 still means a mismatch (GNU Make reports exit 2). Archived-source G07 replay uses `--pr1-engine` to verify the exact
reference engine bytes, and rejects a wrong SHA-256.
