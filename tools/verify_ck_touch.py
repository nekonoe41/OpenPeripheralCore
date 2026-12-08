#!/usr/bin/env python3
"""Host adapter-contract checks using approved external vendor API headers.

The vendor algorithms are not executed here; the separate exact-device linker
gate must use the real archives. No sensing or physical timing claim is made.
"""
from __future__ import annotations

import argparse
import copy
import json
from pathlib import Path
import subprocess

import configure_ck_touch as config

ROOT = Path(__file__).resolve().parents[1]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vendor-root", type=Path,
                        default=ROOT / "build/vendor/touch-4.4.0/package")
    parser.add_argument("--sanitize", action="store_true", help="enable host ASan and UBSan")
    args = parser.parse_args()
    vendor = args.vendor_root / "output/files/api/dspic"
    if not (vendor / "features/acq/qtm_acq_dspic33c_ptg_0x004d_api.h").is_file():
        raise SystemExit("prepare the approved pinned vendor package first")
    out = ROOT / "build/ck-touch/host-contract"
    config.generate("wheel", out)
    original = json.loads((config.MANIFESTS / "ck-native-touch-wheel.json").read_text())
    for mutate in (
        lambda c: c.update(target="dsPIC33CK1024MP710"),
        lambda c: c.update(partner_an=0),
        lambda c: c["touch_wires"][0].update(an=0),
        lambda c: c["clock"].update(pll_post2=4),
        lambda c: c["scrollers"][1].update(sensor_mask=28),
        lambda c: c.update(disabled_capabilities=[]),
        lambda c: c.update(charge_share_delay=1024),
    ):
        bad = copy.deepcopy(original)
        mutate(bad)
        try:
            config.validate(bad)
        except ValueError:
            pass
        else:
            raise AssertionError("unsafe/mismatched manifest accepted")
    include = [ROOT / "tests/port_extender/ck_touch_mock", ROOT / "include",
               ROOT / "targets/dspic33ck256mp508", out, vendor / "common",
               vendor / "features/acq", vendor / "features/scroller"]
    binary = out / "provider-contract"
    command = ["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-pedantic",
               *(["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.sanitize else []),
               "-DCK_TOUCH_HOST_TEST", "-DCK_NATIVE_TOUCH", "-D__dsPIC33CK256MP508__",
               *["-I" + str(p) for p in include],
               str(ROOT / "tests/port_extender/ck_touch_provider_contract.c"),
               str(ROOT / "targets/dspic33ck256mp508/ck_touch_provider.c"),
               str(ROOT / "src/core/touch.c"), str(ROOT / "src/core/time.c"),
               "-o", str(binary)]
    subprocess.run(command, check=True)
    for mode in ("state", "timeout", "early_irq", "late_completion", "scroller_reburst",
                 "processing_deadline", "unexpected_busy"):
        subprocess.run([str(binary), mode], check=True)
    safety = out / "clock-fault"
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-pedantic",
                    "-DCK_NORMAL_EXTENDER_DM330030", "-DCK_NATIVE_TOUCH",
                    *["-I" + str(ROOT / p) for p in
                      ("tests/port_extender/ck_mock", "include",
                       "experimental/normal-port-extender", "targets/dspic33ck256mp508")],
                    str(ROOT / "tests/port_extender/ck_touch_clock_fault.c"),
                    str(ROOT / "tests/port_extender/ck_mock/ck_registers.c"),
                    "-o", str(safety)], check=True)
    subprocess.run([str(safety)], check=True)
    print("CK native-touch manifest negative checks: PASS; HIL NOT_RUN")


if __name__ == "__main__":
    main()
