"""Compile and compare the C transport with the kernel ISO-TP stack on existing vcan.

Does not create interfaces or access physical CAN. Exit 77 means BLOCKED, never PASS.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys


def main():
    here = Path(__file__).resolve().parent
    root = here.parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--interface", required=True)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--out", type=Path, default=root / "build/linux_can_isotp_interop.json")
    args = parser.parse_args()
    result = {"status": "FAILED", "scope": "LINUX_VCAN_ISOTP_INTEROPERABILITY",
              "platform": platform.platform(), "kernel": platform.release(),
              "hardware_tested": False, "linux_isotp_interop_tested": False,
              "interface": args.interface, "commands": []}
    sources = [root / "include/vhrc_can_transport.h", root / "src/vhrc_can_transport.c",
               here / "test_isotp_interop.c", Path(__file__).resolve()]
    result["source_sha256"] = {str(p.relative_to(root)): hashlib.sha256(p.read_bytes()).hexdigest()
                               for p in sources}
    exit_code = 1
    try:
        if sys.platform != "linux":
            result.update(status="BLOCKED", reason="Linux SocketCAN required")
            exit_code = 77
        else:
            binary = root / "build/linux_can/test_isotp_interop"
            binary.parent.mkdir(parents=True, exist_ok=True)
            cc = [args.cc]
            commands = [cc + ["--version"],
                        cc + ["-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic",
                              "-I" + str(root / "include"), str(root / "src/vhrc_can_transport.c"),
                              str(here / "test_isotp_interop.c"), "-o", str(binary)],
                        [str(binary), args.interface]]
            for index, command in enumerate(commands):
                completed = subprocess.run(command, cwd=root, text=True, capture_output=True, timeout=45)
                result["commands"].append({"command": command, "cwd": str(root),
                                           "returncode": completed.returncode,
                                           "stdout": completed.stdout, "stderr": completed.stderr})
                if index == 2:
                    observations = [json.loads(line) for line in completed.stdout.splitlines() if line.strip()]
                    result["observations"] = observations
                    if completed.returncode == 77:
                        result.update(status="BLOCKED", reason="vcan/kernel prerequisites unavailable; see raw output")
                        exit_code = 77
                    elif completed.returncode == 0 and observations and observations[-1].get("status") == "PASS":
                        if observations[-1].get("cases") != 16 or not observations[-1].get("linux_isotp_interop_tested"):
                            raise RuntimeError("independent interop completion evidence missing")
                        result.update(status="PASS", linux_isotp_interop_tested=True)
                        exit_code = 0
                    else:
                        raise RuntimeError("interop exchange failed")
                elif completed.returncode:
                    raise RuntimeError("compiler command failed")
            if any(hashlib.sha256(p.read_bytes()).hexdigest() != result["source_sha256"][str(p.relative_to(root))]
                   for p in sources):
                raise RuntimeError("source changed during interop check")
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        result.update(status="FAILED", error=str(error), linux_isotp_interop_tested=False)
        exit_code = 1
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": result["status"], "report": str(args.out)}, ensure_ascii=False))
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
