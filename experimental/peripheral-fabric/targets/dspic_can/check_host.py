"""Compile the MCC adapter against pinned existing official headers, read-only.

No download, target driver compilation, board initialization or CAN traffic.
An existing checkout or exact header-only snapshot is sufficient.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys

COMMIT = "06a7943e1c114f5853f7eab8d959fb4bbb57c98f"
REPOSITORY = "microchip-pic-avr-examples/dspic33ck-curiosity-canfd"
PREFIX = "dspic33ck-curiosity-canfd.X/mcc_generated_files/can/"
# Original Git bytes use the one-byte copyright character in a comment.
# Exact LF and Git-for-Windows CRLF checkouts are both admitted; all other
# content changes, including a UTF-8 re-encoding, fail these byte fingerprints.
HEADERS = {
    "can_interface.h": {
        "git_blob": "5080f256061c9abbc86443dc21b79f8d31c92437",
        "lf_sha256": "50ad58f9d44180f4e3188544f4006b131cc889cbe3b6999370099a79470ddcc5",
        "crlf_sha256": "3285fc3583d679f9e2566301a4655058e42aac9642d7187774ee281fc890ce67",
    },
    "can_types.h": {
        "git_blob": "c22086546dd4858555e523a8c76243eb14f6cf27",
        "lf_sha256": "14323c198ab1295baf825db5f5c1ba42bee60c00331765727df92a050a6d7701",
        "crlf_sha256": "9681584763286e67301001291e35f4ff782c367c8aa239b717301f8f3b4edcea",
    },
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def header_evidence(dependency):
    result = {}
    for name, expected in HEADERS.items():
        path = dependency / PREFIX / name
        raw = path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        if sha not in (expected["lf_sha256"], expected["crlf_sha256"]):
            raise ValueError("pinned header SHA-256 mismatch: " + str(path))
        canonical = raw.replace(b"\r\n", b"\n")
        blob = hashlib.sha1(b"blob " + str(len(canonical)).encode() + b"\0" + canonical).hexdigest()
        if blob != expected["git_blob"]:
            raise ValueError("pinned Git blob mismatch: " + str(path))
        result[PREFIX + name] = {
            "raw_sha256": sha, "canonical_git_blob": blob,
            "line_endings": "LF" if sha == expected["lf_sha256"] else "CRLF",
        }
    return result


def main():
    here = Path(__file__).resolve().parent
    root = here.parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--out", type=Path, default=root / "build/mcc_can_host.json")
    args = parser.parse_args()
    dependency, output = args.source_dir.resolve(), args.out.resolve()
    build = root / "build/dspic_can_host"
    if output.is_relative_to(dependency) or build.resolve().is_relative_to(dependency):
        parser.error("report/build output must not be inside the external source directory")
    report = {
        "status": "FAILED", "scope": "HOST_REAL_MCC_HEADER_MOCK",
        "target_built": False, "hardware_tested": False,
        "upstream": {"repository": REPOSITORY, "commit": COMMIT,
                     "verified_scope": "the two listed header contents only"},
        "source_directory": str(dependency), "platform": platform.platform(),
        "python": sys.version, "commands": [],
    }

    def run(command):
        record = {"command": command, "cwd": str(root)}
        report["commands"].append(record)
        completed = subprocess.run(command, cwd=root, text=True, encoding="utf-8",
                                   errors="replace", capture_output=True, timeout=60)
        record.update(returncode=completed.returncode, stdout=completed.stdout,
                      stderr=completed.stderr)
        if completed.returncode:
            raise RuntimeError("command failed: " + command[0])
        return record

    before = None
    own = [root / "include/vhrc_can_transport.h", root / "src/vhrc_can_transport.c",
           here / "mcc_can_adapter.h", here / "mcc_can_adapter.c",
           here / "test_mcc_can_adapter.c", Path(__file__).resolve()]
    try:
        before = header_evidence(dependency)
        report["headers_before"] = before
        report["adapter_source_sha256"] = {str(p.relative_to(root)): digest(p) for p in own}
        run([args.cc, "--version"])
        build.mkdir(parents=True, exist_ok=True)
        binary = build / ("test_mcc_can_adapter.exe" if os.name == "nt" else "test_mcc_can_adapter")
        command = [args.cc, "-std=c11", "-O3", "-Wall", "-Wextra", "-Wpedantic",
                   "-Werror", "-UNDEBUG", "-I" + str(root / "include"),
                   "-I" + str(here), "-I" + str(dependency / PREFIX),
                   str(root / "src/vhrc_can_transport.c"), str(here / "mcc_can_adapter.c"),
                   str(here / "test_mcc_can_adapter.c"), "-o", str(binary)]
        run(command)
        execution = run([str(binary)])
        result = json.loads(execution["stdout"])
        if result.get("scope") != report["scope"] or result.get("target_execution") is not False or not result.get("checks"):
            raise ValueError("missing Host-only test completion marker")
        report["result"] = result
        if any(digest(p) != report["adapter_source_sha256"][str(p.relative_to(root))] for p in own):
            raise RuntimeError("adapter/transport source changed during this check")
        report["status"] = "PASS_HOST_MOCK"
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
    finally:
        if before is not None:
            try:
                after = header_evidence(dependency)
                report["headers_after"] = after
                report["external_headers_unchanged"] = before == after
                if before != after:
                    raise ValueError("external header bytes changed during check")
            except (OSError, ValueError) as error:
                report["status"] = "FAILED"
                report["external_headers_unchanged"] = False
                report["error"] = str(error)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": report["status"], "report": str(output)}))
    return 0 if report["status"] == "PASS_HOST_MOCK" else 1


if __name__ == "__main__":
    raise SystemExit(main())
