#!/usr/bin/env python3
"""Windows/Linux evaluation host: FT232H D0..D3 SPI, D4 READY, 3.3V only.

No programming action. The demo requires a freshly reset evaluation image.
The session journal must survive runs and must not be restored to an old copy.
See experimental/normal-port-extender/EVALUATION_JA.md before connecting pins.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import sys
import time

from normal_port_extender_frame import FRAME_SIZE, request, reply


def reserve_session(path: Path) -> int:
    """Append+fsync before use; exclusive lock and partial records fail closed.

    This is a single trusted host's monotonic journal, not device authentication.
    A stale lock from a crashed process deliberately requires manual recovery.
    POSIX also syncs new directory entries. Windows uses file fsync only; this
    evaluation host does not qualify freshness after host power/storage loss.
    """
    missing = []
    ancestor = path.parent
    while not ancestor.exists():
        missing.append(ancestor)
        ancestor = ancestor.parent
    path.parent.mkdir(parents=True, exist_ok=True)
    lock = path.with_name(path.name + ".lock")
    try:
        fd = os.open(lock, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError as exc:
        raise RuntimeError(f"session journal locked: {lock}; close other hosts first") from exc
    try:
        os.close(fd)
        data = path.read_bytes() if path.exists() else b""
        if data and not data.endswith(b"\n"):
            raise RuntimeError("incomplete session journal; do not truncate or reuse it")
        previous = 0
        for row in data.splitlines():
            if not row.isdigit() or int(row) != previous + 1:
                raise RuntimeError("invalid session journal; do not reset it")
            previous = int(row)
        if previous >= 0xffffffff:
            raise RuntimeError("session space exhausted; provision a reviewed new replay domain")
        current = previous + 1
        with path.open("ab") as stream:
            stream.write(f"{current}\n".encode("ascii"))
            stream.flush()
            os.fsync(stream.fileno())
        if os.name == "posix":
            # File fsync alone does not persist a newly-created directory entry.
            # Sync from the file's containing directory to the first existing
            # ancestor, including every directory made above, before returning.
            for directory in dict.fromkeys([path.parent, *(p.parent for p in missing)]):
                directory_fd = os.open(directory, os.O_RDONLY | getattr(os, "O_DIRECTORY", 0))
                try:
                    os.fsync(directory_fd)
                finally:
                    os.close(directory_fd)
        return current
    finally:
        lock.unlink()


class Ft232hLink:
    """One dedicated adapter and one slave; long explicit SS phases for polling.

    Host sleep is a minimum delay, never a real-time guarantee. READY and valid
    CRC/sequence replies remain mandatory. No other process may use this link.
    """
    def __init__(self, url: str, frequency: int = 1000):
        if frequency != 1000:
            raise ValueError("initial evaluation profile requires 1000 Hz SCK")
        from pyftdi.spi import SpiController  # optional dependency, only live CLI
        self.controller = SpiController(cs_count=1, turbo=False)
        try:
            self.controller.configure(url, frequency=frequency)
            self.port = self.controller.get_port(cs=0, freq=frequency, mode=0)
            self.port.set_mode(0, cs_hold=1)
            if not 0 < self.port.frequency <= 1000:
                raise RuntimeError("adapter actual SCK exceeds evaluation ceiling")
            self.gpio = self.controller.get_gpio()
            self.gpio.set_direction(0x10, 0)  # D4 input only
            self.port.force_select(True)
            self.gpio.read()  # USB round trip: preceding CS command has executed
        except BaseException:
            self.controller.close()
            raise

    def exchange(self, frame: bytes) -> bytes:
        if len(frame) != FRAME_SIZE:
            raise ValueError("exactly 48 byte-aligned bytes required")
        time.sleep(0.002)  # minimum SS-high interval after previous transaction
        deadline = time.monotonic() + 3.0
        while not self.gpio.read() & 0x10:
            if time.monotonic() >= deadline:
                raise TimeoutError("READY stayed low: check image, reset, wiring and 3.3V")
            time.sleep(0.002)
        try:
            self.port.force_select(False)
            self.gpio.read()
            time.sleep(0.002)  # permit task-context slave to observe selection
            # This full-duplex exchange returns the PREVIOUS command response.
            received = self.port.exchange(frame, start=False, stop=False, duplex=True)
        finally:
            self.port.force_select(True)
            self.gpio.read()
        if len(received) != FRAME_SIZE:
            raise RuntimeError("adapter returned a short frame")
        return bytes(received)

    def close(self):
        try:
            self.port.force_select(True)
            self.gpio.read()
        finally:
            self.controller.close()


class EvalClient:
    def __init__(self, link, timeout: float = 8.0):
        self.link, self.timeout = link, timeout
        self.session = self.sequence = 0
        self.discovery = None

    def _repeat(self, frame: bytes, matches) -> dict:
        deadline = time.monotonic() + self.timeout
        while time.monotonic() < deadline:
            try:
                result = reply(self.link.exchange(frame))
            except ValueError:  # CRC/old FIFO corruption: identical retry only
                continue
            if matches(result):
                return result
        raise TimeoutError("no matching terminal response; outputs recover by device lease")

    def hello(self) -> dict:
        result = self._repeat(request("hello"), lambda r: r["opcode"] == "hello"
                              and r["status"] == "ok" and r["phase"] == "idle")
        self.discovery = result["discovery"]
        return result

    def start(self, journal: Path) -> dict:
        hello = self.hello()
        if hello["session"] or not hello["needs_session"]:
            raise RuntimeError("reset the evaluation board, then rerun; existing sessions are not reused")
        if hello["armed"] or hello["faulted"] or not hello["safe_confirmed_by_hal"]:
            raise RuntimeError("board did not report a safe, unarmed boot")
        session = reserve_session(journal)
        result = self._repeat(request("session", session),
                              lambda r: r["opcode"] == "session" and r["session"] == session)
        if result["status"] != "ok" or result["phase"] != "applied" \
                or result["armed"] or result["needs_session"]:
            raise RuntimeError(f"SESSION failed: {result}")
        self.session = session
        return result

    def command(self, opcode: str, arg: int = 0, *, allow_expired=False) -> dict:
        if not self.session:
            raise RuntimeError("SESSION handshake is required")
        sequence = self.sequence + 1
        frame = request(opcode, self.session, sequence, arg)
        result = self._repeat(frame, lambda r: r["session"] == self.session
                              and r["sequence"] == sequence and r["opcode"] == opcode
                              and r["phase"] in ("applied", "failed"))
        # Even a failed native command may have consumed its sequence.
        self.sequence = max(self.sequence, result["accepted_sequence"])
        if result["status"] != "ok" or result["phase"] != "applied" \
                or (result["health"] != "ok" and not allow_expired):
            raise RuntimeError(f"{opcode} failed: {result}")
        return result

    def state(self) -> dict:
        # HELLO cannot be confused with an earlier command result; its current
        # accepted/applied/health fields safely resynchronize a cleanup DISARM.
        result = self.hello()
        if result["session"] != self.session:
            raise RuntimeError("board reset or another host changed the session")
        self.sequence = max(self.sequence, result["accepted_sequence"])
        return result

    def disarm(self) -> dict:
        self.state()
        result = self.command("disarm", allow_expired=True)
        if result["armed"] or not result["safe_confirmed_by_hal"]:
            raise RuntimeError("safe output acknowledgement missing")
        return result


def demonstration(client: EvalClient, journal: Path, hold: float, lease_test: bool) -> list:
    results = [{"step": "session", "reply": client.start(journal)}]
    capabilities = client.discovery
    if capabilities["lease_ticks"] * capabilities["tick_resolution_us"] < 5_000_000:
        raise RuntimeError("evaluation image must provide at least a 5 second lease")
    try:
        if capabilities["adc"]:
            results.append({"step": "adc", "reply": client.command("adc-read")})
        results.append({"step": "arm", "reply": client.command("arm")})
        if capabilities["gpio"]:
            results.append({"step": "gpio-high", "reply": client.command("gpio-write", 1)})
            results.append({"step": "gpio-read", "reply": client.command("gpio-read")})
        client.command("keepalive")
        if capabilities["pwm"]:
            results.append({"step": "pwm-25-percent", "reply": client.command("pwm-duty", 250000)})
            results.append({"step": "pwm-start", "reply": client.command("pwm-start")})
        if lease_test:
            seconds = capabilities["lease_ticks"] * capabilities["tick_resolution_us"] / 1e6
            time.sleep(seconds + 0.25)
            state = client.state()
            if state["armed"] or not state["safe_confirmed_by_hal"] or state["health"] != "expired":
                raise RuntimeError(f"lease safe-state acknowledgement failed: {state}")
            results.append({"step": "lease-expiry", "reply": state})
        else:
            deadline = time.monotonic() + hold
            while time.monotonic() < deadline:
                client.command("keepalive")
                time.sleep(0.2)
        results.append({"step": "disarm", "reply": client.disarm()})
        return results
    except BaseException:
        try:
            client.disarm()
        except Exception as cleanup:
            print(f"DISARM unconfirmed ({cleanup}); disconnect loads and allow lease expiry", file=sys.stderr)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("probe", "demo", "lease-test"))
    parser.add_argument("--url", default="ftdi://ftdi:232h/1")
    parser.add_argument("--frequency", type=int, default=1000)
    parser.add_argument("--hold", type=float, default=10.0)
    base = Path(os.environ.get("LOCALAPPDATA", str(Path.home() / ".local/state")))
    parser.add_argument("--journal", type=Path, default=base / "OpenPeripheralCore/sessions.txt")
    args = parser.parse_args()
    if not 0 <= args.hold <= 300:
        parser.error("hold must be 0..300 seconds")
    link = None
    try:
        link = Ft232hLink(args.url, args.frequency)
        client = EvalClient(link)
        result = client.hello() if args.mode == "probe" else demonstration(
            client, args.journal, args.hold, args.mode == "lease-test")
        print(json.dumps({"result": "PASS", "observations": result,
                          "physical_output_measurement": "USER_REQUIRED"}, indent=2))
    except (Exception, KeyboardInterrupt) as exc:
        print(json.dumps({"result": "FAIL", "error": str(exc)}), file=sys.stderr)
        return 1
    finally:
        if link is not None:
            link.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
