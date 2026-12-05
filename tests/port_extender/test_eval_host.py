"""Host journal, previous-frame correlation and FT232H control regressions."""
import importlib.util
from pathlib import Path
import struct
import sys
import tempfile
import types
import unittest
from unittest.mock import patch
import zlib

TOOLS = Path(__file__).resolve().parents[2] / "tools"
sys.path.insert(0, str(TOOLS))
import normal_port_extender_eval as host


def response(op=0, session=0, sequence=0, status=0, phase=0, flags=12,
             accepted=0, applied=0, health=0, data=(7, 5000, 1000, 4095)):
    frame = bytearray(48)
    frame[:8] = bytes((80, 82, 1, op, status, phase, flags, health))
    struct.pack_into("<IIIIIIII", frame, 8, session, sequence, accepted, applied, *data)
    struct.pack_into("<I", frame, 44, zlib.crc32(frame[:44]))
    return bytes(frame)


class Pipeline:
    def __init__(self):
        self.current = response()
        self.session = self.accepted = 0
        self.frames = []
        self.armed = False
        self.executions = 0

    def exchange(self, frame):
        old = self.current
        self.frames.append(frame)
        op = frame[3]
        session, sequence, _ = struct.unpack_from("<III", frame, 8)
        flags = 4 | (1 if self.armed else 0) | (0 if self.session else 8)
        if op == 0:
            self.current = response(session=self.session, flags=flags,
                                    accepted=self.accepted, applied=self.accepted)
        elif op == 11:
            self.session = session
            self.current = response(op=11, session=session, phase=2, flags=4, data=(0, 0, 0, 0))
        else:
            if sequence > self.accepted:
                self.executions += 1
                self.accepted = sequence
                if op == 2:
                    self.armed = True
                if op == 3:
                    self.armed = False
            self.current = response(op, session, sequence, phase=2,
                                    flags=4 | int(self.armed), accepted=sequence, applied=sequence)
        return old


class HostTests(unittest.TestCase):
    def test_journal_reserves_before_use(self):
        with tempfile.TemporaryDirectory() as tmp:
            journal = Path(tmp) / "state" / "sessions.txt"
            self.assertEqual(host.reserve_session(journal), 1)
            self.assertEqual(host.reserve_session(journal), 2)
            self.assertEqual(journal.read_bytes(), b"1\n2\n")
            self.assertFalse(journal.with_name("sessions.txt.lock").exists())

    def test_partial_corrupt_and_locked_journal_fail_closed(self):
        with tempfile.TemporaryDirectory() as tmp:
            journal = Path(tmp) / "sessions.txt"
            for content in (b"1", b"1\n3\n", b"0\n", b"x\n", b"\n"):
                journal.write_bytes(content)
                with self.subTest(content=content), self.assertRaises(RuntimeError):
                    host.reserve_session(journal)
                self.assertEqual(journal.read_bytes(), content)
            journal.with_name("sessions.txt.lock").touch()
            with self.assertRaises(RuntimeError):
                host.reserve_session(journal)

    def test_fsync_failure_never_returns_token(self):
        with tempfile.TemporaryDirectory() as tmp:
            journal = Path(tmp) / "sessions.txt"
            with patch.object(host.os, "fsync", side_effect=OSError("disk failure")):
                with self.assertRaises(OSError):
                    host.reserve_session(journal)
            # A written but unconfirmed reservation is consumed, never reused.
            self.assertEqual(host.reserve_session(journal), 2)

    def test_handshake_pipeline_identical_retries(self):
        with tempfile.TemporaryDirectory() as tmp:
            link = Pipeline()
            client = host.EvalClient(link)
            client.start(Path(tmp) / "sessions.txt")
            self.assertEqual(client.session, 1)
            self.assertEqual(client.sequence, 0)
            self.assertEqual(link.executions, 0)
            result = client.command("arm")
            self.assertTrue(result["armed"])
            self.assertEqual(link.executions, 1)
            self.assertEqual(link.frames[-1], link.frames[-2])
            client.disarm()
            self.assertFalse(link.armed)
            self.assertEqual(client.sequence, 2)

    def test_existing_device_session_refused_without_allocating(self):
        with tempfile.TemporaryDirectory() as tmp:
            journal = Path(tmp) / "sessions.txt"
            link = Pipeline()
            link.session = 77
            link.current = response(session=77, flags=4)
            with self.assertRaisesRegex(RuntimeError, "reset"):
                host.EvalClient(link).start(journal)
            self.assertFalse(journal.exists())

    def test_malformed_reply_retries_same_frame(self):
        good = response(2, 8, 1, phase=2, flags=5, accepted=1, applied=1)
        frames = []
        responses = iter((b"bad", good))
        link = types.SimpleNamespace(exchange=lambda f: (frames.append(f), next(responses))[1])
        client = host.EvalClient(link)
        client.session = 8
        client.command("arm")
        self.assertEqual(frames[0], frames[1])

    def test_failed_command_consumes_accepted_sequence_and_raises(self):
        link = types.SimpleNamespace(exchange=lambda f: response(10, 8, 1, status=8,
                                     phase=3, flags=6, accepted=1, health=8))
        client = host.EvalClient(link)
        client.session = 8
        with self.assertRaises(RuntimeError):
            client.command("adc-read")
        self.assertEqual(client.sequence, 1)

    def test_reset_detected_without_arming(self):
        client = host.EvalClient(Pipeline())
        client.session = 8
        with self.assertRaisesRegex(RuntimeError, "reset"):
            client.state()

    def test_demo_cleans_up(self):
        with tempfile.TemporaryDirectory() as tmp:
            link = Pipeline()
            result = host.demonstration(host.EvalClient(link), Path(tmp) / "sessions.txt", 0, False)
            self.assertFalse(link.armed)
            self.assertEqual(result[-1]["step"], "disarm")


class AdapterTests(unittest.TestCase):
    def make_adapter(self, failure=None):
        events = []
        class FakeController:
            def __init__(self, **kwargs):
                events.append(("construct", kwargs))
            def configure(self, url, **kwargs):
                events.append(("configure", url, kwargs))
            def get_port(self, **kwargs):
                events.append(("port", kwargs))
                return self
            def get_gpio(self):
                return self
            frequency = 1000
            def set_mode(self, *args, **kwargs):
                events.append(("mode", args, kwargs))
            def set_direction(self, mask, direction):
                events.append(("direction", mask, direction))
            def force_select(self, level):
                events.append(("cs", level))
            def read(self):
                events.append(("gpio",))
                return 0x10
            def exchange(self, frame, **kwargs):
                events.append(("exchange", kwargs))
                if failure:
                    raise failure
                return bytes(48)
            def close(self):
                events.append(("close",))
        module = types.ModuleType("pyftdi.spi")
        module.SpiController = FakeController
        with patch.dict(sys.modules, {"pyftdi.spi": module}):
            link = host.Ft232hLink("ftdi://ftdi:232h/1")
        return link, events

    def test_ready_cs_setup_duplex_and_release(self):
        link, events = self.make_adapter()
        with patch.object(host.time, "sleep"):
            self.assertEqual(len(link.exchange(bytes(48))), 48)
        self.assertIn(("direction", 16, 0), events)
        self.assertIn(("exchange", {"start": False, "stop": False, "duplex": True}), events)
        self.assertEqual(events[-2:], [("cs", True), ("gpio",)])
        link.close()
        self.assertEqual(events[-1], ("close",))

    def test_exception_releases_cs(self):
        link, events = self.make_adapter(OSError("USB disconnected"))
        with patch.object(host.time, "sleep"), self.assertRaises(OSError):
            link.exchange(bytes(48))
        self.assertEqual(events[-2:], [("cs", True), ("gpio",)])

    def test_bad_frequency_and_frame_are_rejected(self):
        with self.assertRaises(ValueError):
            host.Ft232hLink("unused", 100)
        link, _ = self.make_adapter()
        with self.assertRaises(ValueError):
            link.exchange(bytes(47))


if __name__ == "__main__":
    unittest.main()
