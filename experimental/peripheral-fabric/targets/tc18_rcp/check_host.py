"""Replay CAN boundary observations against pinned, unchanged TC18 simulator C.

Requires an existing source directory; no download or external source changes.
Success reproduces model limitations, not TC18/CAN conformance or hardware.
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
    parser.add_argument("--out", type=Path,
                        default=root / "build/tc18_can_host_audit.json")
    args = parser.parse_args()
    dependency = args.source_dir.resolve()
    output = args.out.resolve()
    manifest_path = here / "source_manifest.json"
    harness = here / "audit_can.c"
    report = {
        "status": "FAILED",
        "scope": "HOST_MODEL_BOUNDARY_AUDIT",
        "hardware_tested": False,
        "specification_conformance_proved": False,
        "full_segsim_executed": False,
        "platform": platform.platform(),
        "python": sys.version,
        "source_directory": str(dependency),
        "commands": [],
        "builds": [],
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
        expected = {item["path"]: item["sha256"] for item in manifest["files"]}
        actual = {path: digest(dependency / path) for path in expected}
        report["upstream_source_sha256"] = actual
        mismatches = [path for path in expected if actual[path] != expected[path]]
        if mismatches:
            raise RuntimeError("pinned source hash mismatch: " + ", ".join(mismatches))
        own_sources = [harness, Path(__file__).resolve(), manifest_path]
        report["audit_source_sha256"] = {
            str(path.relative_to(root)): digest(path) for path in own_sources
        }
        run([args.cc, "--version"])
        build_dir = root / "build/tc18_can_audit"
        build_dir.mkdir(parents=True, exist_ok=True)
        upstream_c = ["rc_server/endpoints.c", "rc_server/rcs_core.c",
                      "rc_client/rcc_core.c", "core/avtp_1722.c", "core/rcp_crc32p4.c"]
        variants = [
            ("default", []),
            ("segsim_capacity", ["-DRCS_REQ_PL_MAX=1440", "-DEP_RSP_MAX=1440"]),
        ]
        for name, definitions in variants:
            executable = build_dir / (name + (".exe" if os.name == "nt" else ""))
            command = [args.cc, "-std=c99", "-O1", "-g", "-Wall", "-Wextra",
                       "-Werror", "-UNDEBUG", "-I" + str(dependency)]
            command += definitions + [str(harness)]
            command += [str(dependency / path) for path in upstream_c]
            command += ["-o", str(executable)]
            compile_record = run(command)
            execution = run([str(executable)])
            observations = [json.loads(line) for line in execution["stdout"].splitlines()
                            if line.strip()]
            if not observations or not observations[-1].get("audit_observations_reproduced"):
                raise RuntimeError("audit completion marker missing: " + name)
            report["builds"].append({
                "name": name, "definitions": definitions,
                "compile_returncode": compile_record["returncode"],
                "run_returncode": execution["returncode"],
                "observations": observations,
            })
        if any(digest(dependency / path) != expected[path] for path in expected):
            raise RuntimeError("external source changed during audit")
        if any(digest(path) != report["audit_source_sha256"][str(path.relative_to(root))]
               for path in own_sources):
            raise RuntimeError("audit source changed during audit")
        report["status"] = "OBSERVATIONS_REPRODUCED"
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": report["status"], "report": str(output)}, ensure_ascii=False))
    return 0 if report["status"] == "OBSERVATIONS_REPRODUCED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
