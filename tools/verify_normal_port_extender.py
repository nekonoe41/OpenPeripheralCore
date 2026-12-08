#!/usr/bin/env python3
"""Host-only normal Extender verification; does not build firmware or run HIL."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def run(command):
    print("+", " ".join(map(str, command)), flush=True)
    subprocess.run(list(map(str, command)), cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true", help="enable host address/undefined sanitizers")
    args = parser.parse_args()
    compiler = (os.environ.get("CC") or shutil.which("cc") or
                shutil.which("gcc") or shutil.which("clang"))
    if not compiler:
        parser.error("no host C compiler")
    out = ROOT / "build/port-extender"
    out.mkdir(parents=True, exist_ok=True)
    tests = [ROOT / "tests/port_extender/test_port_extender.c",
             ROOT / "tests/port_extender/test_transport.c"]
    tests += sorted((ROOT / "tests/port_extender").glob("review_*.c"))
    for test in tests:
        exe = out / (test.stem + ("_sanitized" if args.sanitize else ""))
        flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g"] if args.sanitize else []
        run([compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic", *flags,
             "-I", ROOT / "include", "-I", ROOT / "experimental/normal-port-extender",
             ROOT / "src/core/time.c", ROOT / "src/core/adc_math.c", ROOT / "src/core/touch.c",
             ROOT / "experimental/normal-port-extender/port_extender.c",
             ROOT / "experimental/normal-port-extender/pe_spi_transport.c", test, "-o", exe])
        run([exe])
    driver_tests = {
        "mc": {
            "includes": ["tests/port_extender/mc_mock", "targets/pic32cm1216mc00048"],
            "defines": ["-DMC_NORMAL_EXTENDER_TEST"],
            "sources": ["tests/port_extender/mc_test_spi.c",
                        "targets/pic32cm1216mc00048/mc_normal_extender_board.c",
                        "targets/pic32cm1216mc00048/mc_normal_extender_spi.c", "src/core/time.c"],
        },
        "ck": {
            "includes": ["tests/port_extender/ck_mock", "targets/dspic33ck256mp508"],
            "defines": [],
            "sources": ["tests/port_extender/ck_mock/ck_registers.c",
                        "tests/port_extender/ck_test_normal_extender.c",
                        "targets/dspic33ck256mp508/ck_normal_extender.c",
                        "targets/dspic33ck256mp508/ck_normal_extender_board.c",
                        "targets/dspic33ck256mp508/ck_hal.c", "targets/dspic33ck256mp508/ck_pwm.c",
                        "experimental/normal-port-extender/port_extender.c",
                        "experimental/normal-port-extender/pe_spi_transport.c",
                        "src/core/time.c", "src/core/adc_math.c", "src/core/pwm_math.c", "src/core/touch.c"],
        },
        "ak": {
            "includes": ["tests/port_extender/ak_mock", "targets/dspic33ak128mc105"],
            "defines": [],
            "sources": ["targets/dspic33ak128mc105/ak_normal_extender.c",
                        "targets/dspic33ak128mc105/ak_normal_extender_hal.c",
                        "tests/port_extender/ak_mock_registers.c", "tests/port_extender/ak_register_driver.c",
                        "experimental/normal-port-extender/port_extender.c",
                        "experimental/normal-port-extender/pe_spi_transport.c",
                        "src/core/time.c", "src/core/adc_math.c", "src/core/pwm_math.c", "src/core/touch.c"],
        },
    }
    driver_tests["mc-eval"] = {**driver_tests["mc"],
        "defines": ["-DMC_NORMAL_EXTENDER_TEST", "-DMC_NORMAL_EXTENDER_EV15N46A"],
        "sources": [*driver_tests["mc"]["sources"],
                    "targets/pic32cm1216mc00048/mc_normal_extender_ev15n46a.c"]}
    driver_tests["ck-eval"] = {**driver_tests["ck"],
        "defines": ["-DCK_NORMAL_EXTENDER_DM330030"],
        "sources": [path.replace("targets/dspic33ck256mp508/ck_hal.c",
                    "targets/dspic33ck256mp508/ck_normal_extender_hal.c")
                    for path in driver_tests["ck"]["sources"]]}
    driver_tests["mc-eval-gpio"] = {
        "includes": ["tests/port_extender/mc_mock", "targets/pic32cm1216mc00048"],
        "defines": ["-DMC_NORMAL_EXTENDER_EV15N46A"],
        "sources": ["tests/port_extender/mc_test_eval_gpio.c",
                    "targets/pic32cm1216mc00048/mc_normal_extender_platform.c"],
    }
    driver_tests["ak106"] = {
        "includes": ["tests/port_extender/ak106_mock", "targets/dspic33ak128mc106"],
        "defines": [],
        "sources": ["targets/dspic33ak128mc106/ak_normal_extender.c",
                    "targets/dspic33ak128mc106/ak_normal_extender_hal.c",
                    "targets/dspic33ak128mc106/ak_normal_extender_board.c",
                    "tests/port_extender/ak106_mock_registers.c", "tests/port_extender/ak106_register_driver.c",
                    "experimental/normal-port-extender/port_extender.c",
                    "experimental/normal-port-extender/pe_spi_transport.c",
                    "src/core/time.c", "src/core/adc_math.c", "src/core/pwm_math.c", "src/core/touch.c"],
    }
    driver_tests["mtch2120"] = {
        "includes": [], "defines": ["-DTEST_MTCH2120_BRIDGE"],
        "sources": ["tests/port_extender/test_mtch2120.c",
                    "experimental/normal-port-extender/touch/mtch2120.c",
                    "experimental/normal-port-extender/touch/pe_mtch2120.c",
                    "src/core/touch.c", "src/core/time.c"],
    }
    driver_tests["ck-mtch2120-i2c"] = {
        "includes": ["tests/port_extender/ck_mtch2120_mock", "targets/dspic33ck256mp508"],
        "defines": [],
        "sources": ["tests/port_extender/ck_mtch2120_test_i2c.c",
                    "targets/dspic33ck256mp508/ck_mtch2120_i2c.c", "src/core/time.c"],
    }
    for name, spec in driver_tests.items():
        exe = out / (name + "_driver" + ("_sanitized" if args.sanitize else ""))
        include_flags = [flag for directory in ["include", "experimental/normal-port-extender", *spec["includes"]]
                         for flag in ("-I", ROOT / directory)]
        run([compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic", *flags,
             *include_flags, *spec["defines"], *[ROOT / path for path in spec["sources"]], "-o", exe])
        run([exe])
    run([sys.executable, "-m", "unittest", "discover", "-s", "tests/port_extender", "-p", "test_*.py", "-v"])
    print("HOST_ONLY_PASS: exact-target slave firmware compile/link and physical HIL NOT_RUN")


if __name__ == "__main__":
    main()
