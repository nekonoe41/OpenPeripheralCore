# SPDX-License-Identifier: Apache-2.0
"""Golden, functional, and negative tests for OpenPeripheralCore G05."""

from __future__ import annotations

import pathlib
import sys
import unittest

G05_DIR = pathlib.Path(__file__).resolve().parent
if str(G05_DIR) not in sys.path:
    sys.path.insert(0, str(G05_DIR))

from capture_model import (  # noqa: E402
    CaptureError,
    ChannelSpec,
    LogicAnalyzer,
    McuHalStatus,
    NO_HW_PERF_DISCLAIMER,
    TimeBase,
    TriggerConfig,
)
from exporters import encode_vcd_id, export_csv, export_vcd  # noqa: E402

GOLDEN_DIR = G05_DIR / "golden"


class TestG05GoldenAndModel(unittest.TestCase):
    def test_golden_rising_wrap_missing_csv_and_vcd(self) -> None:
        channels = [
            ChannelSpec("spi_sck", domain="spi", pin_token=0x0100),
            ChannelSpec("spi_mosi", domain="spi", pin_token=0x0101),
            ChannelSpec("i2c_sda", domain="i2c", pin_token=0x0200),
            ChannelSpec("pwm0", domain="pwm", pin_token=0x0300),
        ]
        la = LogicAnalyzer(
            channels=channels,
            buffer_capacity=6,
            trigger=TriggerConfig(
                mode="rising",
                channel=0,
                pre_trigger_samples=2,
                post_trigger_samples=3,
            ),
            timebase=TimeBase(resolution_us=10, tick_bits=32),
        )

        # 8 pre-trigger samples over capacity=6 -> 2 ring wrap-arounds + 32-bit tick wrap
        pre_stream = [
            (0xFFFFFFF8, 0b0000),
            (0xFFFFFFF9, 0b0010),
            (0xFFFFFFFA, 0b0100),
            (0xFFFFFFFB, 0b1000),
            (0xFFFFFFFC, 0b0000),
            (0xFFFFFFFD, 0b0010),
            (0xFFFFFFFE, 0b0110),
            (0xFFFFFFFF, 0b1000),
        ]
        for tick, val in pre_stream:
            self.assertEqual(la.push_sample(tick, val), McuHalStatus.OK)

        # Trigger on rising edge of ch0 (spi_sck: 0 -> 1) at wrapped tick 0
        self.assertEqual(la.push_sample(0x00000000, 0b1001), McuHalStatus.OK)
        # Missing sample + two post-trigger samples (last identical to verify VCD end timestamp)
        self.assertEqual(la.record_missing(0x00000001), McuHalStatus.OK)
        self.assertEqual(la.push_sample(0x00000002, 0b1011), McuHalStatus.OK)
        self.assertEqual(la.push_sample(0x00000003, 0b1011), McuHalStatus.OK)

        snap = la.snapshot()
        self.assertEqual(snap.state, "COMPLETE")
        self.assertTrue(snap.triggered)
        self.assertEqual(snap.trigger_seq, 8)
        self.assertEqual(snap.trigger_tick, 0)
        self.assertEqual(snap.wrap_count, 2)
        self.assertEqual(snap.missing_count, 1)
        self.assertFalse(snap.overflow)
        self.assertEqual(snap.overflow_lost_count, 0)
        self.assertEqual([s.seq for s in snap.samples], [6, 7, 8, 9, 10, 11])

        actual_csv = export_csv(snap)
        expected_csv = (GOLDEN_DIR / "rising_wrap_missing.csv").read_text(encoding="utf-8")
        self.assertEqual(actual_csv, expected_csv)

        actual_vcd = export_vcd(snap, date_str="2026-12-07")
        expected_vcd = (GOLDEN_DIR / "rising_wrap_missing.vcd").read_text(encoding="utf-8")
        self.assertEqual(actual_vcd, expected_vcd)

    def test_golden_overflow_consistency_csv_and_vcd(self) -> None:
        channels = [
            ChannelSpec("gpio0", domain="gpio", pin_token=0x0001),
            ChannelSpec("gpio1", domain="gpio", pin_token=0x0002),
        ]
        la = LogicAnalyzer(
            channels=channels,
            buffer_capacity=4,
            trigger=TriggerConfig(
                mode="mask",
                mask=0b11,
                match=0b10,
                pre_trigger_samples=1,
                post_trigger_samples=4,  # 1 + 1 + 4 = 6 > capacity 4 -> 2 overflowed
            ),
            timebase=TimeBase(resolution_us=1, tick_bits=32),
        )

        for tick, val in [
            (100, 0b00),
            (101, 0b01),
            (102, 0b10),  # trigger
            (103, 0b11),
            (104, 0b01),
            (105, 0b00),  # overflow #1
            (106, 0b10),  # overflow #2
        ]:
            self.assertEqual(la.push_sample(tick, val), McuHalStatus.OK)

        snap = la.snapshot()
        self.assertEqual(snap.state, "COMPLETE")
        self.assertTrue(snap.overflow)
        self.assertEqual(snap.overflow_lost_count, 2)
        self.assertEqual([s.seq for s in snap.samples], [1, 2, 3, 4])

        actual_csv = export_csv(snap)
        expected_csv = (GOLDEN_DIR / "overflow_consistent.csv").read_text(encoding="utf-8")
        self.assertEqual(actual_csv, expected_csv)

        actual_vcd = export_vcd(snap, date_str="2026-12-07")
        expected_vcd = (GOLDEN_DIR / "overflow_consistent.vcd").read_text(encoding="utf-8")
        self.assertEqual(actual_vcd, expected_vcd)

    def test_falling_edge_and_missing_sample_suppresses_false_edge(self) -> None:
        channels = [ChannelSpec("gpio0"), ChannelSpec("gpio1")]
        la = LogicAnalyzer(
            channels=channels,
            buffer_capacity=5,
            trigger=TriggerConfig(
                mode="falling",
                channel=0,
                pre_trigger_samples=1,
                post_trigger_samples=1,
            ),
        )
        la.push_sample(0, 0b01)
        la.record_missing(1)
        # ch0 is 0 here, but previous slot was missing -> MUST NOT trigger falling edge
        la.push_sample(2, 0b00)
        self.assertFalse(la.snapshot().triggered)

        la.push_sample(3, 0b01)
        la.push_sample(4, 0b00)  # true falling edge 1 -> 0
        la.push_sample(5, 0b10)  # post-trigger sample
        snap = la.snapshot()
        self.assertTrue(snap.triggered)
        self.assertEqual(snap.trigger_seq, 4)
        self.assertEqual(snap.state, "COMPLETE")
        self.assertEqual([s.seq for s in snap.samples], [3, 4, 5])

    def test_edge_and_mask_and_explicit_overflow(self) -> None:
        channels = [ChannelSpec("clk", domain="spi"), ChannelSpec("cs_n", domain="gpio")]
        la = LogicAnalyzer(
            channels=channels,
            buffer_capacity=4,
            trigger=TriggerConfig(
                mode="edge_and_mask",
                channel=0,
                mask=0b10,
                match=0b00,  # rising clk while cs_n == 0
                pre_trigger_samples=1,
                post_trigger_samples=1,
            ),
        )
        la.push_sample(0, 0b10)  # cs_n=1, clk=0
        la.push_sample(1, 0b11)  # rising clk, but cs_n=1 -> no trigger
        self.assertFalse(la.snapshot().triggered)
        la.push_sample(2, 0b00)  # cs_n=0, clk=0
        la.push_sample(3, 0b01)  # rising clk & cs_n=0 -> trigger!
        la.record_overflow(5)
        la.push_sample(4, 0b00)
        snap = la.snapshot()
        self.assertEqual(snap.trigger_seq, 3)
        self.assertTrue(snap.overflow)
        self.assertEqual(snap.overflow_lost_count, 5)

    def test_vcd_id_encoding_and_empty_capture_export(self) -> None:
        self.assertEqual(encode_vcd_id(0), "!")
        self.assertEqual(encode_vcd_id(93), "~")
        self.assertEqual(encode_vcd_id(94), "!!")

        la = LogicAnalyzer(channels=[ChannelSpec("gpio0")], buffer_capacity=2)
        snap = la.snapshot()
        csv_out = export_csv(snap)
        vcd_out = export_vcd(snap, date_str="2026-12-07")
        self.assertIn("seq,tick,rel_time_us,missing,gpio0\n", csv_out)
        self.assertIn("$enddefinitions $end\n", vcd_out)
        self.assertNotIn("$dumpvars", vcd_out)

    def test_negative_cases(self) -> None:
        ch = [ChannelSpec("gpio0"), ChannelSpec("gpio1")]

        # Buffer size 0 / negative
        for cap in (0, -4):
            with self.assertRaises(CaptureError) as cm:
                LogicAnalyzer(channels=ch, buffer_capacity=cap)
            self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        # Empty / duplicate channels / invalid domain / invalid pin_token
        with self.assertRaises(CaptureError) as cm:
            LogicAnalyzer(channels=[], buffer_capacity=4)
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        with self.assertRaises(CaptureError) as cm:
            LogicAnalyzer(channels=[ChannelSpec("dup"), ChannelSpec("dup")], buffer_capacity=4)
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        with self.assertRaises(CaptureError) as cm:
            ChannelSpec("bad_dom", domain="can")
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        with self.assertRaises(CaptureError) as cm:
            ChannelSpec("bad_pin", pin_token=0x10000)
        self.assertEqual(cm.exception.status, McuHalStatus.ERANGE)

        # Invalid trigger channel
        for bad_ch in (-1, 2, None):
            with self.assertRaises(CaptureError) as cm:
                LogicAnalyzer(
                    channels=ch,
                    buffer_capacity=4,
                    trigger=TriggerConfig(mode="rising", channel=bad_ch),
                )
            self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        # Invalid trigger mode / mask / pre_trigger_samples
        with self.assertRaises(CaptureError) as cm:
            LogicAnalyzer(
                channels=ch,
                buffer_capacity=4,
                trigger=TriggerConfig(mode="invalid_mode"),
            )
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        with self.assertRaises(CaptureError) as cm:
            LogicAnalyzer(
                channels=ch,
                buffer_capacity=4,
                trigger=TriggerConfig(mode="mask", mask=0),
            )
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        with self.assertRaises(CaptureError) as cm:
            LogicAnalyzer(
                channels=ch,
                buffer_capacity=4,
                trigger=TriggerConfig(mode="mask", mask=0b100),
            )
        self.assertEqual(cm.exception.status, McuHalStatus.ERANGE)

        with self.assertRaises(CaptureError) as cm:
            LogicAnalyzer(
                channels=ch,
                buffer_capacity=4,
                trigger=TriggerConfig(mode="none", pre_trigger_samples=4),
            )
        self.assertEqual(cm.exception.status, McuHalStatus.ERANGE)

        # Invalid timebase
        with self.assertRaises(CaptureError) as cm:
            TimeBase(resolution_us=0)
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        # Out-of-range sample value, invalid missing value, push after COMPLETE
        la = LogicAnalyzer(
            channels=ch,
            buffer_capacity=4,
            trigger=TriggerConfig(mode="none", pre_trigger_samples=0, post_trigger_samples=0),
        )
        with self.assertRaises(CaptureError) as cm:
            la.push_sample(0, 0b100)
        self.assertEqual(cm.exception.status, McuHalStatus.ERANGE)

        with self.assertRaises(CaptureError) as cm:
            la.push_sample(0, 0b01, missing=True)
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)

        self.assertEqual(la.push_sample(0, 0b01), McuHalStatus.OK)
        with self.assertRaises(CaptureError) as cm:
            la.push_sample(1, 0b00)
        self.assertEqual(cm.exception.status, McuHalStatus.ESTATE)

        with self.assertRaises(CaptureError) as cm:
            la.record_overflow(0)
        self.assertEqual(cm.exception.status, McuHalStatus.EINVAL)


if __name__ == "__main__":
    print(f"[G05 NOTICE] {NO_HW_PERF_DISCLAIMER}", flush=True)
    unittest.main(verbosity=2)
