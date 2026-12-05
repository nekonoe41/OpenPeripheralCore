"""Independent Python wire-vector and malformed-reply regression tests."""
import importlib.util
from pathlib import Path
import struct
import unittest
import zlib

SPEC = importlib.util.spec_from_file_location("codec", Path(__file__).resolve().parents[2] / "tools/normal_port_extender_frame.py")
codec = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(codec)


class WireCodecTests(unittest.TestCase):
    def test_host_session_handshake(self):
        frame = codec.request("session", 123)
        self.assertEqual(frame[3], 11)
        self.assertEqual(struct.unpack_from("<III", frame, 8), (123, 0, 0))
        for args in (("session", 0), ("session", 123, 1), ("session", 123, 0, 1)):
            with self.assertRaises(ValueError):
                codec.request(*args)
        frame = bytearray(self.make_reply())
        frame[6] |= 8
        struct.pack_into("<I", frame, 8, 0)
        struct.pack_into("<I", frame, 44, zlib.crc32(frame[:44]))
        self.assertTrue(codec.reply(bytes(frame))["needs_session"])

    def test_request_golden_vector(self):
        frame = codec.request("gpio-write", 0x12345678, 0x01020304, 1)
        self.assertEqual(frame.hex(), "5045010500000000785634120403020101000000000000000000000000000000000000000000000000000000c076b130")
        self.assertEqual(len(frame), 48)

    def test_request_validation(self):
        for args in (("hello", 1, 0, 0), ("status", 1, 1, 0), ("arm", 1, 0, 0),
                     ("arm", 0, 1, 0), ("gpio-write", 1, 1, 2), ("pwm-duty", 1, 1, 1000001),
                     ("adc-read", 1, 1, 1), ("bad", 1, 1, 0), ("arm", -1, 1, 0)):
            with self.subTest(args=args), self.assertRaises(ValueError):
                codec.request(*args)

    @staticmethod
    def make_reply():
        frame = bytearray(48)
        frame[:8] = b"PR\1\0\0\0\4\0"
        struct.pack_into("<IIIIIIIIi", frame, 8, 123, 0, 2, 1, 7, 100, 1000, 4095, -3)
        struct.pack_into("<I", frame, 44, zlib.crc32(frame[:44]))
        return bytes(frame)

    def test_reply_discovery_and_native_status(self):
        parsed = codec.reply(self.make_reply())
        self.assertEqual(parsed["session"], 123)
        self.assertEqual(parsed["hal_status"], -3)
        self.assertEqual(parsed["discovery"]["lease_ticks"], 100)
        self.assertTrue(parsed["safe_confirmed_by_hal"])

    def test_reply_mutations(self):
        good = self.make_reply()
        for i in range(len(good)):
            frame = bytearray(good)
            frame[i] ^= 1
            with self.subTest(offset=i), self.assertRaises(ValueError):
                codec.reply(bytes(frame))
        for frame in (b"", good[:-1], good + b"\0"):
            with self.assertRaises(ValueError):
                codec.reply(frame)

    def test_unknown_opcode_rejection_can_be_decoded(self):
        frame = bytearray(self.make_reply())
        frame[3] = 255
        frame[4] = 6
        frame[5] = 3
        struct.pack_into("<I", frame, 44, zlib.crc32(frame[:44]))
        self.assertEqual(codec.reply(bytes(frame))["opcode"], "unknown-255")

    def test_reply_unknown_fields(self):
        for index in range(4, 8):
            frame = bytearray(self.make_reply())
            frame[index] = 255
            struct.pack_into("<I", frame, 44, zlib.crc32(frame[:44]))
            with self.subTest(index=index), self.assertRaises(ValueError):
                codec.reply(bytes(frame))


if __name__ == "__main__":
    unittest.main()
