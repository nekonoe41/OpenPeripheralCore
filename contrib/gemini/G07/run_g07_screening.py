#!/usr/bin/env python3
"""Isolated RTL equivalence regression and Yosys area screening for G07.

Runs strictly in a temporary directory without mutating repository files outside
contrib/gemini/G07/. Reports generic 4-LUT, FF, and BLE lower-bound = max(LUT4, FF)
separately and preserves the BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE boundary.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile
from typing import Any

G07_DIR = pathlib.Path(__file__).resolve().parent
REPO_ROOT = G07_DIR.parents[2]

BASE_SHA = "6b85fc881be6e0ef342c7c45079e2e3eb599ad07"
PR1_SHA = "1cb1091f5d308b532c8bfa0c5b39dc091cf4ac4a"

BASE_ENGINE = REPO_ROOT / "rtl/q35_true_cpu_less_r3_engine_v2.sv"
BASE_FRONTEND = REPO_ROOT / "rtl/q35_true_cpu_less_r3_spi_frontend.sv"
BASE_TOP = REPO_ROOT / "rtl/q35_true_cpu_less_r3_top_v2.sv"

G07_ENGINE = G07_DIR / "rtl/q35_true_cpu_less_r3_engine_v2_g07.sv"
G07_TOP = G07_DIR / "rtl/q35_true_cpu_less_r3_top_v2_g07.sv"
G07_EQ_TB = G07_DIR / "tb/tb_g07_equivalence.sv"
G07_TOP_TB = G07_DIR / "tb/tb_g07_top_spi.sv"


def run_cmd(cmd: list[str], *, cwd: pathlib.Path = REPO_ROOT) -> subprocess.CompletedProcess[str]:
    print("+", " ".join(cmd), flush=True)
    proc = subprocess.run(cmd, cwd=cwd, text=True, capture_output=True)
    if proc.stdout:
        print(proc.stdout, end="" if proc.stdout.endswith("\n") else "\n", flush=True)
    if proc.stderr:
        print(proc.stderr, end="" if proc.stderr.endswith("\n") else "\n", file=sys.stderr, flush=True)
    if proc.returncode != 0:
        raise SystemExit(f"Command failed (rc={proc.returncode}): {' '.join(cmd)}")
    return proc


def parse_yosys_stat(json_path: pathlib.Path, module: str) -> dict[str, Any]:
    raw = json.loads(json_path.read_text(encoding="utf-8"))
    modules = raw["modules"]
    module_key = module if module in modules else f"\\{module}"
    entry = modules[module_key]
    by_type = entry.get("num_cells_by_type", {})
    lut4 = sum(int(v) for k, v in by_type.items() if "LUT" in k.upper() or k == "$lut")
    ff = sum(int(v) for k, v in by_type.items() if any(tok in k.upper() for tok in ("DFF", "SDFF", "ADFF")))
    return {
        "module": module,
        "generic_4lut": lut4,
        "ff": ff,
        "ble_lower_bound": max(lut4, ff),
        "num_cells": int(entry.get("num_cells", 0)),
        "num_cells_by_type": by_type,
    }


def yosys_screen(yosys: str, tmp: pathlib.Path, label: str, top_mod: str, srcs: list[pathlib.Path], abc_script: pathlib.Path | None = None) -> dict[str, Any]:
    out = tmp / f"{label}.json"
    src_args = " ".join(str(p) for p in srcs)
    abc_opts = f" -script {abc_script}" if abc_script else ""
    script = (
        f"read_verilog -sv {src_args}; "
        f"hierarchy -check -top {top_mod}; "
        "proc; flatten; opt; memory; opt; techmap; opt; "
        f"abc -lut 4{abc_opts}; clean; "
        f"tee -o {out} stat -json"
    )
    run_cmd([yosys, "-q", "-p", script])
    res = parse_yosys_stat(out, top_mod)
    res["label"] = label
    return res


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pr1-engine", type=pathlib.Path,
                        help="Pinned engine RTL from the public PR #1 snapshot")
    parser.add_argument("--abc-script", type=pathlib.Path,
                        help="Use this ABC script for all mapped baseline/candidate designs")
    parser.add_argument("--max-engine-ble", type=int,
                        help="Fail if the isolated G07 engine exceeds this generic lower bound")
    args = parser.parse_args()
    if args.abc_script:
        args.abc_script = args.abc_script.resolve()
    if args.pr1_engine is None:
        pr1_data = subprocess.run(
            ["git", "show", f"{PR1_SHA}:rtl/q35_true_cpu_less_r3_engine_v2.sv"],
            cwd=REPO_ROOT, capture_output=True, check=True,
        ).stdout
    else:
        pr1_data = args.pr1_engine.read_bytes()
    if hashlib.sha256(pr1_data).hexdigest() != (
        "dfeb6c9323a580c34dd5b3ecf93776d20a326ea3fb7a7acc034b62e02ccc71ff"
    ):
        raise SystemExit("PR #1 engine RTL SHA-256 mismatch")
    iverilog = shutil.which("iverilog")
    vvp = shutil.which("vvp")
    yosys = shutil.which("yosys")
    if not (iverilog and vvp and yosys):
        raise SystemExit("iverilog, vvp, and yosys are required")

    print("=== G07 Tool Versions ===", flush=True)
    run_cmd([yosys, "-V"])
    proc_iv = subprocess.run([iverilog, "-V"], text=True, capture_output=True)
    print("\n".join(proc_iv.stdout.splitlines()[:2]), flush=True)

    with tempfile.TemporaryDirectory(prefix="g07_screen_") as tmp_str:
        tmp = pathlib.Path(tmp_str)

        print("\n=== 1. Isolated RTL Equivalence & Regression Simulation ===", flush=True)
        eq_vvp = tmp / "g07_equiv.vvp"
        run_cmd([
            iverilog, "-g2012", "-Wall", "-s", "tb_g07_equivalence",
            "-o", str(eq_vvp), str(BASE_ENGINE), str(G07_ENGINE), str(G07_EQ_TB),
        ])
        run_cmd([vvp, str(eq_vvp)])

        top_vvp = tmp / "g07_top_spi.vvp"
        run_cmd([
            iverilog, "-g2012", "-Wall", "-s", "tb_g07_top_spi",
            "-o", str(top_vvp),
            str(BASE_ENGINE), str(G07_ENGINE), str(BASE_FRONTEND),
            str(BASE_TOP), str(G07_TOP), str(G07_TOP_TB),
        ])
        run_cmd([vvp, str(top_vvp)])

        print("\n=== 2. Yosys Generic 4-LUT / FF / BLE Lower-Bound Screening ===", flush=True)
        pr1_engine = tmp / "pr1_engine_v2.sv"
        pr1_engine.write_bytes(pr1_data)

        results = [
            yosys_screen(yosys, tmp, "base_engine", "q35_true_cpu_less_r3_engine_v2", [BASE_ENGINE], args.abc_script),
            yosys_screen(yosys, tmp, "base_top", "q35_true_cpu_less_r3_top_v2", [BASE_ENGINE, BASE_FRONTEND, BASE_TOP], args.abc_script),
            yosys_screen(yosys, tmp, "pr1_engine", "q35_true_cpu_less_r3_engine_v2", [pr1_engine], args.abc_script),
            yosys_screen(yosys, tmp, "pr1_top", "q35_true_cpu_less_r3_top_v2", [pr1_engine, BASE_FRONTEND, BASE_TOP], args.abc_script),
            yosys_screen(yosys, tmp, "g07_engine", "q35_true_cpu_less_r3_engine_v2_g07", [G07_ENGINE], args.abc_script),
            yosys_screen(yosys, tmp, "g07_top", "q35_true_cpu_less_r3_top_v2_g07", [G07_ENGINE, BASE_FRONTEND, G07_TOP], args.abc_script),
        ]

        print("\n=== 3. Screening Summary (Generic 4-LUT / FF / BLE Lower-Bound) ===", flush=True)
        print(f"{'Target':14s} | {'generic 4-LUT':>13s} | {'FF':>5s} | {'BLE LB=max(L,F)':>15s} | {'Total Cells':>11s}")
        print("-" * 70)
        for r in results:
            print(
                f"{r['label']:14s} | {r['generic_4lut']:13d} | {r['ff']:5d} | "
                f"{r['ble_lower_bound']:15d} | {r['num_cells']:11d}"
            )
        print("\nDeployment boundary: BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE")
        print("NOTE: Generic Yosys 4-LUT/FF screening does NOT claim official Microchip CLB fit.")
        if args.max_engine_ble is not None:
            engine = next(row for row in results if row["label"] == "g07_engine")
            if engine["ble_lower_bound"] > args.max_engine_ble:
                raise SystemExit("G07 generic engine exceeds requested LUT4/FF lower bound")


if __name__ == "__main__":
    main()
