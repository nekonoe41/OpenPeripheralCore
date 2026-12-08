#!/usr/bin/env python3
"""Validate an exact CK native-touch stage and write original adapter config.

No vendor generator or acquisition algorithm is executed. The resulting header
contains only our board configuration and stays in ignored build/.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFESTS = ROOT / "experimental/normal-port-extender/touch"
CHANNELS = [12, 17, 15, 18, 19, 6, 11, 3]
PORTS = ["RC0", "RC6", "RC3", "RD10", "RD11", "RB1", "RB9", "RA3"]
HEADER_PINS = [5, 12, 17, 19, 28, 22, 24, 20]
STAGES = {"buttons": (2, 0), "slider": (5, 1), "wheel": (8, 2)}
SHA256 = "c3346ca3d101f691dc06a5b922013750b482c239d7e530f3d7a76809e3f38763"


def validate(config: dict) -> None:
    stage = config.get("stage")
    if stage not in STAGES:
        raise ValueError("unsupported CK touch stage")
    nodes, scrollers = STAGES[stage]
    exact = {
        "schema_version": 1, "target": "dsPIC33CK256MP508", "board": "DM330030 Rev2.0",
        "node_count": nodes, "scroller_count": scrollers, "button_mask": 3,
        "vendor_package": "@mchp-mcc/touch-library", "vendor_version": "4.4.0",
        "vendor_sha256": SHA256, "partner_an": 10, "shield_an": 2,
        "partner_connection": "LEFT UNCONNECTED", "driven_shield_plus": False,
        "position_bits": 8, "oversampling": 64, "digital_gain": 1,
        "scan_period_us": 20000, "acquisition_timeout_us": 100000, "max_age_us": 100000,
    }
    for name, value in exact.items():
        if config.get(name) != value:
            raise ValueError(f"unsupported {name}")
    clock = {"frc_hz": 8000000, "pll_pre": 1, "pll_feedback": 64,
             "pll_post1": 4, "pll_post2": 2, "fpllo_hz": 64000000,
             "fosc_hz": 32000000, "fcy_hz": 16000000,
             "ccp9_prescale": 16, "tick_hz": 1000000}
    if config.get("clock") != clock:
        raise ValueError("unsupported clock/time profile")
    wires = config.get("touch_wires", [])
    if len(wires) != nodes:
        raise ValueError("wrong electrode count")
    for i, wire in enumerate(wires):
        if (wire.get("an"), wire.get("port"), wire.get("host_connector"),
            wire.get("host_pin")) != (CHANNELS[i], PORTS[i], "J1", HEADER_PINS[i]):
            raise ValueError(f"unreviewed electrode mapping at logical node {i}")
    expected_scrollers = []
    if scrollers:
        expected_scrollers.append({"kind": "slider", "sensor_mask": 28,
                                   "position_bits": 8, "electrodes": 3})
    if scrollers > 1:
        expected_scrollers.append({"kind": "wheel", "sensor_mask": 224,
                                   "position_bits": 8, "electrodes": 3})
    if config.get("scrollers") != expected_scrollers:
        raise ValueError("unreviewed logical scroller mapping")
    for key, minimum, maximum in (("charge_share_delay", 8, 1023), ("threshold", 1, 255)):
        value = config.get(key)
        if type(value) is not int or not minimum <= value <= maximum:
            raise ValueError(f"invalid {key}")
    if config.get("disabled_capabilities") != ["PE_CAP_ADC"]:
        raise ValueError("ordinary ADC must remain disabled")


def generate(stage: str, output: Path, manifest: Path | None = None) -> Path:
    source = manifest or MANIFESTS / f"ck-native-touch-{stage}.json"
    data = source.read_bytes()
    config = json.loads(data)
    validate(config)
    if config["stage"] != stage:
        raise ValueError("stage and manifest do not match")
    output.mkdir(parents=True, exist_ok=True)
    path = output / "ck_touch_config.h"
    rows = [f"{{Y(2), Y({an}), {config['charge_share_delay']}u, GAIN_1, FILTER_LEVEL_64}}"
            for an in CHANNELS[:config["node_count"]]]
    masks = {letter: 0 for letter in "ABCD"}
    for port in PORTS[:config["node_count"]] + ["RB7", "RB8"]:
        masks[port[1]] |= 1 << int(port[2:])
    text = ["/* Original board configuration; no vendor algorithm. */",
            "#ifndef CK_TOUCH_CONFIG_H", "#define CK_TOUCH_CONFIG_H",
            f"#define CK_TOUCH_NODE_COUNT {config['node_count']}u",
            f"#define CK_TOUCH_SCROLLER_COUNT {config['scroller_count']}u",
            "#define CK_TOUCH_PARTNER_AN 10u",
            "#define CK_TOUCH_AN_CHANNELS { " + ", ".join(str(n) + "u" for n in CHANNELS[:config["node_count"]]) + " }",
            f"#define CK_TOUCH_THRESHOLD {config['threshold']}u",
            "#define CK_TOUCH_SCAN_US 20000UL",
            "#define CK_TOUCH_ACQUISITION_TIMEOUT_US 100000UL",
            "#define CK_TOUCH_MAX_AGE_US 100000UL",
            *[f"#define CK_TOUCH_PORT_{letter}_MASK UINT16_C(0x{mask:04x})"
              for letter, mask in masks.items()],
            "#define CK_TOUCH_NODE_INITIALIZERS { " + ", ".join(rows) + " }",
            "#endif", ""]
    path.write_text("\n".join(text))
    proof = {"target": config["target"], "stage": stage,
             "manifest": source.name, "manifest_sha256": hashlib.sha256(data).hexdigest(),
             "config_sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
             "provider": "Microchip Touch 4.4.0 binary acquisition/key/scroller API",
             "algorithm_generation": "NONE", "physical_hil": "NOT_RUN"}
    (output / "config-evidence.json").write_text(json.dumps(proof, indent=2) + "\n")
    return path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", choices=STAGES)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    path = generate(args.stage, args.output or ROOT / "build/ck-touch" / args.stage,
                    args.manifest)
    print(path)


if __name__ == "__main__":
    main()
