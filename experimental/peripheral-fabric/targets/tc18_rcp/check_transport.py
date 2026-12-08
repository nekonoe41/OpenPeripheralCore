"""Compare unchanged TC18 client/server PDUs over FIFO and RCP-over-CAN-FD.

The dependency must already exist; it is hash checked and never edited.
Frozen-clock host delivery proves these traces, not bus timing or target fit.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    here = Path(__file__).resolve().parent
    root = here.parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--out", type=Path, default=root / "build/rcp_can_transport.json")
    args = parser.parse_args()
    dependency = args.source_dir.resolve()
    if args.out.resolve().is_relative_to(dependency) or (root / "build").resolve().is_relative_to(dependency):
        parser.error("report/build output must not be inside the external source directory")
    report = {"status": "FAILED", "scope": "HOST_RCP_PDU_DIFFERENTIAL",
              "hardware_tested": False, "target_ram_fit_proved": False,
              "iso_tp_conformance_certified": False, "clock_frozen": True,
              "platform": platform.platform(), "python": sys.version,
              "sanitizers": args.sanitize, "commands": [], "variants": []}

    def run(command):
        env = dict(os.environ)
        if args.sanitize:
            env["ASAN_OPTIONS"] = "detect_leaks=0"
            report["asan_options"] = env["ASAN_OPTIONS"]
        result = subprocess.run(command, cwd=root, env=env, text=True,
                                capture_output=True, timeout=60)
        record = {"command": command, "cwd": str(root), "returncode": result.returncode,
                  "stdout": result.stdout, "stderr": result.stderr}
        report["commands"].append(record)
        if result.returncode:
            raise RuntimeError("command failed: " + " ".join(command))
        return result.stdout

    def comparable(records):
        return {"pdu_sequences": [[r["hex"] for r in records
                                  if r["kind"] == "pdu" and r["side"] == side]
                                 for side in (0, 1)],
                "events": [[r["value"] for r in records
                            if r["kind"] == "event" and r["side"] == side]
                           for side in ("client", "server")],
                "state": [r for r in records if r["kind"] == "state"],
                "commands": [r for r in records if r["kind"] == "command"]}

    try:
        manifest_path = here / "source_manifest.json"
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        report["upstream"] = {key: manifest[key] for key in ("repository", "commit")}
        expected = {f["path"]: f["sha256"] for f in manifest["files"]}
        actual = {p: sha(dependency / p) for p in expected}
        report["upstream_source_sha256"] = actual
        if expected != actual:
            raise RuntimeError("pinned upstream source hash mismatch")
        own_paths = [Path(__file__).resolve(), manifest_path, here / "check_transport.c",
                     here / "reference_port.c", here / "port_can_fd.c", here / "port_can_fd.h",
                     here / "server_can_fd.c", here / "server_can_fd.h",
                     here / "test_port_can_fd.c", root / "include/vhrc_can_transport.h",
                     root / "src/vhrc_can_transport.c"]
        own = {str(p.relative_to(root)): sha(p) for p in own_paths}
        report["implementation_source_sha256"] = own
        run([args.cc, "--version"])
        build = root / "build/rcp_can_transport"
        build.mkdir(parents=True, exist_ok=True)
        upstream = ["rc_server/endpoints.c", "rc_server/rcs_core.c", "rc_client/rcc_core.c",
                    "core/avtp_1722.c", "core/rcp_crc32p4.c"]
        common = [args.cc, "-std=c99", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                  "-UNDEBUG", "-I" + str(dependency), "-I" + str(root / "include")]
        if args.sanitize:
            common += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        suffix = ".exe" if os.name == "nt" else ""
        port_test = build / ("port_boundaries" + suffix)
        run(common + [str(here / "test_port_can_fd.c"), str(here / "port_can_fd.c"),
                      str(root / "src/vhrc_can_transport.c"), "-o", str(port_test)])
        report["port_boundary_result"] = json.loads(run([str(port_test)]))
        variants = [("rc5_default", [], []),
                    ("rc5_compact", ["-DRCS_REQ_PER_EP=1", "-DVHRC_RCP_SERVER_TX_SLOTS=1",
                                     "-DVHRC_RCP_SERVER_RX_SLOTS=1"], []),
                    ("rc1_map_capacity", ["-DRCS_REQ_PER_EP=1", "-DRCS_REQ_PL_MAX=334",
                                          "-DEP_RSP_MAX=334"], ["rc1"])]
        for name, defs, arguments in variants:
            records_by_mode = {}
            for mode in ("reference", "can"):
                executable = build / (name + "_" + mode + suffix)
                command = common + defs + [str(here / "check_transport.c")]
                if mode == "reference":
                    command += ["-DVHRC_RCP_DIRECT_REFERENCE", str(here / "reference_port.c")]
                else:
                    command += [str(here / "port_can_fd.c"), str(here / "server_can_fd.c"),
                                str(root / "src/vhrc_can_transport.c")]
                command += [str(dependency / p) for p in upstream] + ["-o", str(executable)]
                run(command)
                records = [json.loads(line) for line in run([str(executable)] + arguments).splitlines()]
                if not records or not records[-1].get("complete"):
                    raise RuntimeError("missing completion marker")
                records_by_mode[mode] = records
            lhs, rhs = [comparable(records_by_mode[m]) for m in ("reference", "can")]
            if lhs != rhs:
                different = [key for key in lhs if lhs[key] != rhs[key]]
                raise RuntimeError(name + " differs: " + ", ".join(different))
            report["variants"].append({"name": name, "definitions": defs,
                                       "all_pdu_bytes_and_events_equal": True,
                                       "state": rhs["state"][0],
                                       "host_layout": next(r for r in records_by_mode["can"]
                                                           if r["kind"] == "host_layout"),
                                       "transport": records_by_mode["can"][-1]})
        if {p: sha(dependency / p) for p in expected} != expected:
            raise RuntimeError("upstream changed during test")
        if {str(p.relative_to(root)): sha(p) for p in own_paths} != own:
            raise RuntimeError("implementation changed during test")
        report["status"] = "HOST_DIFFERENTIAL_PASS"
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": report["status"], "report": str(args.out),
                      "error": report.get("error")}, ensure_ascii=False))
    return 0 if report["status"] == "HOST_DIFFERENTIAL_PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
