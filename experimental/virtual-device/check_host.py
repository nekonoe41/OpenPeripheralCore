"""Execute the existing pinned TC18 EEPROM model without copying/replacing it.

This narrow Host oracle does not run RCP, a physical SPI slave or target timing.
The existing TC18 manifest supplies provenance; external sources are read-only.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    here = Path(__file__).resolve().parent
    root = here.parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--out", type=Path, default=root / "build/virtual_sensor_host.json")
    args = parser.parse_args()
    dependency = args.source_dir.resolve()
    if args.out.resolve().is_relative_to(dependency) or (root / "build").resolve().is_relative_to(dependency):
        parser.error("report/build output must not be inside the external source directory")
    manifest_path = root / "experimental/peripheral-fabric/targets/tc18_rcp/source_manifest.json"
    harness = here / "reuse_eeprom.c"
    report = {
        "status": "FAILED", "scope": "HOST_EXISTING_EEPROM_TRANSACTION_ORACLE",
        "hardware_tested": False, "physical_spi_slave_tested": False,
        "rcp_stack_tested": False, "target_adopted": False,
        "platform": platform.platform(), "python": sys.version,
        "source_directory": str(dependency), "commands": [],
    }

    def run(command):
        completed = subprocess.run(command, cwd=root, text=True,
                                   capture_output=True, timeout=60)
        record = {"command": command, "cwd": str(root),
                  "returncode": completed.returncode,
                  "stdout": completed.stdout, "stderr": completed.stderr}
        report["commands"].append(record)
        if completed.returncode:
            raise RuntimeError("command failed: " + command[0])
        return record

    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        report["upstream"] = {key: manifest[key] for key in ("repository", "commit")}
        paths = {"core/rcp.h", "rc_server/endpoints.c", "rc_server/ep_api.h"}
        expected = {entry["path"]: entry["sha256"] for entry in manifest["files"]
                    if entry["path"] in paths}
        if set(expected) != paths:
            raise RuntimeError("shared manifest does not cover all compiled dependencies")
        actual = {path: digest(dependency / path) for path in expected}
        report["upstream_source_sha256"] = actual
        if actual != expected:
            raise RuntimeError("pinned upstream source hash mismatch")
        own_sources = [harness, Path(__file__).resolve(), manifest_path]
        report["experiment_source_sha256"] = {
            str(path.relative_to(root)): digest(path) for path in own_sources
        }
        run([args.cc, "--version"])
        build_dir = root / "build/virtual_sensor"
        build_dir.mkdir(parents=True, exist_ok=True)
        executable = build_dir / ("reuse_eeprom.exe" if os.name == "nt" else "reuse_eeprom")
        run([args.cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-UNDEBUG",
             "-I" + str(dependency), str(harness), str(dependency / "rc_server/endpoints.c"),
             "-o", str(executable)])
        execution = run([str(executable)])
        observations = [json.loads(line) for line in execution["stdout"].splitlines() if line.strip()]
        if not observations or not observations[-1].get("upstream_model_reused"):
            raise RuntimeError("completion marker missing")
        if any(digest(dependency / path) != expected[path] for path in expected):
            raise RuntimeError("external source changed during experiment")
        if any(digest(path) != report["experiment_source_sha256"][str(path.relative_to(root))]
               for path in own_sources):
            raise RuntimeError("experiment source changed during execution")
        report["observations"] = observations
        report["status"] = "UPSTREAM_MODEL_REUSED"
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": report["status"], "report": str(args.out)}))
    return 0 if report["status"] == "UPSTREAM_MODEL_REUSED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
