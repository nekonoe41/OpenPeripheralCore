"""Host touch semantics and wire validation; no USB or touch algorithm."""
import pathlib
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
from normal_port_extender_eval import EvalClient
from normal_port_extender_frame import request


class TouchHostTests(unittest.TestCase):
    def client(self, results):
        client = EvalClient(None)
        client.discovery = {"touch": True}
        queue = iter(results)
        def command(opcode, arg=0, **kwargs):
            expected, value = next(queue)
            self.assertEqual((opcode, arg), expected)
            return value
        client.command = command
        return client

    def test_buttons_slider_wheel_are_distinct(self):
        client = self.client([
            (("touch-caps", 0), {"data": [15, 255, 3, 2]}),
            (("touch-caps", 1), {"data": [0, 1, 28, 8]}),
            (("touch-caps", 2), {"data": [1, 2, 224, 8]}),
        ])
        caps = client.touch_capabilities()
        self.assertEqual([s["kind"] for s in caps["scrollers"]], ["slider", "wheel"])
        self.assertTrue(caps["raw_supported"])
        client = self.client([(("touch-caps", 0), {"data": [1, 4095, 4095, 0]})])
        self.assertEqual(client.touch_capabilities()["scrollers"], [])

    def test_invalid_capability_masks_fail_closed(self):
        for data in ([7, 255, 3, 0], [1, 1, 2, 0], [16, 1, 1, 0], [1, 0, 0, 0]):
            with self.subTest(data=data), self.assertRaises(RuntimeError):
                self.client([(("touch-caps", 0), {"data": data})]).touch_capabilities()

    def test_snapshot_validity_and_inactive_position(self):
        caps = {"sensor_mask": 31, "button_mask": 3,
                "scrollers": [{"index": 0, "kind": "slider", "sensor_mask": 28, "position_bits": 8}]}
        client = self.client([
            (("touch-sample", 0), {"status": "ok", "data": [42, 0, 28, 1234]}),
            (("touch-masks", 0), {"data": [42, 28, 3, 0]}),
            (("touch-scroller", 0), {"data": [42, 0, 1, 0]}),
        ])
        result = client.touch_snapshot(caps)
        self.assertEqual(result["calibrating_sensors"], 3)
        self.assertEqual(result["valid_sensors"], 28)
        self.assertIsNone(result["scrollers"][0]["position"])
        self.assertFalse(result["scrollers"][0]["detected"])

    def test_mixed_generations_and_invalid_pressed_key_rejected(self):
        caps = {"sensor_mask": 3, "button_mask": 3, "scrollers": []}
        for summary, masks in (([42, 0, 3, 0], [43, 3, 0, 0]),
                               ([42, 1, 0, 0], [42, 0, 3, 0])):
            client = self.client([
                (("touch-sample", 0), {"status": "ok", "data": summary}),
                (("touch-masks", 0), {"data": masks}),
            ])
            with self.assertRaises(RuntimeError):
                client.touch_snapshot(caps)

    def test_unavailable_does_not_become_empty_valid_snapshot(self):
        for status in ("busy", "touch-stale"):
            client = self.client([(("touch-sample", 0), {"status": status, "hal_status": -3})])
            self.assertEqual(client.touch_snapshot({}), {"available": False, "status": status, "hal_status": -3})

    def test_touch_wire_indices_are_bounded(self):
        for op, maximum in (("touch-caps", 4), ("touch-scroller", 3), ("touch-raw", 31)):
            self.assertEqual(len(request(op, 1, 1, maximum)), 48)
            with self.assertRaises(ValueError):
                request(op, 1, 1, maximum + 1)
        with self.assertRaises(ValueError):
            request("touch-sample", 1, 1, 1)


if __name__ == "__main__":
    unittest.main()
