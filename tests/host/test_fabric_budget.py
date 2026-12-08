from fractions import Fraction as F
import unittest
from tools.fabric_budget import (TrafficFlow, collection_delay_us, core_budget,
                                  periodic_count, ram_budget, wire_budget)


class FabricBudgetTests(unittest.TestCase):
    def test_each_core_has_its_own_serial_budget(self):
        for rate, expected in ((1000, "48000"), (10000, "4800"), (48000, "1000")):
            result = core_budget(48_000_000, rate)
            self.assertEqual(result["cycles_per_period"], expected)
            self.assertEqual(result["status"], "UNKNOWN")
        unavailable = core_budget(48_000_000, 1000, target_wcet_cycles=1,
                                  reserved_cycles_per_period=0, core_available=False)
        self.assertEqual(unavailable["status"], "INFEASIBLE")
        overloaded = core_budget(48_000_000, 1000, target_wcet_cycles=48_001,
                                 reserved_cycles_per_period=0, core_available=True)
        self.assertEqual(overloaded["status"], "INFEASIBLE")
        fit = core_budget(48_000_000, 48000, target_wcet_cycles=900,
                          reserved_cycles_per_period=40, core_available=True)
        self.assertEqual(fit["utilization"], "47/50")
        self.assertEqual(fit["status"], "NECESSARY_BOUNDS_FIT")
        self.assertFalse(fit["schedulability_proved"])
        # Two available cores still cannot jointly satisfy this serial job.
        separate = [core_budget(48_000_000, 1000, target_wcet_cycles=75_000,
                                reserved_cycles_per_period=0, core_available=True)
                    for _ in range(2)]
        self.assertTrue(all(c["cycles_per_period"] == "48000" and
                            c["status"] == "INFEASIBLE" for c in separate))

    def test_missing_wcet_or_reserve_never_passes(self):
        for args in ({"target_wcet_cycles": 100, "core_available": True},
                     {"reserved_cycles_per_period": 100, "core_available": True},
                     {"target_wcet_cycles": 100, "reserved_cycles_per_period": 100}):
            self.assertEqual(core_budget(48_000_000, 1000, **args)["status"], "UNKNOWN")
        self.assertEqual(core_budget(48_000_000, 1000, reserved_cycles_per_period=48_001)["status"],
                         "INFEASIBLE")

    def test_explicit_ram_and_known_overcommit(self):
        self.assertEqual(ram_budget({"buffers": 65_537}, capacity_bytes=65_536)["status"], "INFEASIBLE")
        self.assertEqual(ram_budget({"buffers": 60_000}, capacity_bytes=65_536)["status"], "UNKNOWN")
        exact = ram_budget({"buffers": 60_000}, capacity_bytes=65_536, reserved_bytes=5_536)
        self.assertEqual(exact["capacity_bytes"], 65_536)
        self.assertEqual(exact["scope"], "TOTAL_RAM_ANALYTICAL")
        self.assertEqual(exact["remaining_bytes"], 0)
        self.assertEqual(exact["status"], "NECESSARY_BOUNDS_FIT")
        self.assertFalse(exact["linker_or_target_ram_verified"])
        self.assertFalse(exact["bank_and_core_accessibility_verified"])
        self.assertEqual(ram_budget({"buffers": 60_000}, capacity_bytes=65_536, reserved_bytes=5_537)["status"], "INFEASIBLE")

    def test_exact_phase_half_open_window_and_collection(self):
        self.assertEqual(periodic_count(1, 10, 0), 10)
        self.assertEqual(periodic_count(1, 10, "1/10"), 9)
        self.assertEqual(periodic_count("1/3", 10, 0), 4)
        self.assertEqual(periodic_count(0, 10, 0), 0)
        self.assertEqual(periodic_count(1, 10, 1), 0)
        self.assertEqual(periodic_count(1, "3/2", "1/3"), 1)
        self.assertEqual(collection_delay_us(48000, 32), F(3875, 6))
        self.assertEqual(collection_delay_us(1000, 10), 9000)

    def test_minimum_frames_requests_responses_and_nodes(self):
        one = wire_budget([TrafficFlow("request", 0, 1, phase_s=0)], 1)
        self.assertEqual(one["total_wire_bytes"], 84)
        self.assertEqual(one["serialization_us"], "336/5")
        self.assertIsNone(one["end_to_end_latency_us"])
        self.assertEqual(TrafficFlow("minimum", 46, 1).wire_bytes_per_frame, 84)
        self.assertEqual(TrafficFlow("larger", 47, 1).wire_bytes_per_frame, 85)
        flows = [TrafficFlow("request", 8, 1000, node_count=8, phase_s=0),
                 TrafficFlow("response", 32, 1000, node_count=8, phase_s=0)]
        result = wire_budget(flows, "1/1000")
        self.assertEqual(result["total_wire_bytes"], 16 * 84)
        self.assertEqual(result["window_status"], "INFEASIBLE")
        self.assertEqual(result["sustained_rate_status"], "INFEASIBLE")
        self.assertEqual(result["serialization_us"], "5376/5")

    def test_unknown_phase_and_infeasible_known_traffic(self):
        unknown = TrafficFlow("reply", 8, 1000)
        result = wire_budget([unknown], 1)
        self.assertEqual(result["window_status"], "UNKNOWN")
        self.assertIsNone(result["window_utilization"])
        self.assertEqual(result["window_missing"], ["reply.phase_s"])
        self.assertEqual(result["sustained_rate_status"], "NECESSARY_BOUNDS_FIT")
        self.assertEqual(result["sustained_bits_per_second"], "672000")
        self.assertEqual(result["sustained_utilization"], "42/625")
        known = TrafficFlow("known", 8, 1000, node_count=20, phase_s=0)
        over = wire_budget([known, unknown], 1)
        self.assertEqual(over["window_status"], "INFEASIBLE")
        self.assertEqual(over["sustained_rate_status"], "INFEASIBLE")

    def test_window_overcommit_is_not_sustained_overload(self):
        # A 67.2 us allocation cannot fit inside 50 us. This does not make a
        # one-frame-per-second stream impossible when its deadline is later.
        result = wire_budget([TrafficFlow("one_per_second", 0, 1, phase_s=0)],
                             "1/20000")
        self.assertEqual(result["scope"], "ETHERNET_SERIALIZATION_ANALYTICAL")
        self.assertEqual(result["window_scope"], "WINDOW_ALLOCATION")
        self.assertEqual(result["window_status"], "INFEASIBLE")
        self.assertEqual(result["window_utilization"], "168/125")
        self.assertEqual(result["sustained_bits_per_second"], "672")
        self.assertEqual(result["sustained_utilization"], "21/312500")
        self.assertEqual(result["sustained_rate_status"], "NECESSARY_BOUNDS_FIT")
        self.assertNotIn("status", result)
        self.assertFalse(result["schedulability_proved"])

    def test_sustained_overload_does_not_require_a_known_phase(self):
        for phase, window_status in ((None, "UNKNOWN"), (2, "NECESSARY_BOUNDS_FIT")):
            result = wire_budget([TrafficFlow("overloaded", 0, 1000,
                                              node_count=20, phase_s=phase)], 1)
            self.assertEqual(result["window_status"], window_status)
            self.assertEqual(result["sustained_bits_per_second"], "13440000")
            self.assertEqual(result["sustained_utilization"], "168/125")
            self.assertEqual(result["sustained_rate_status"], "INFEASIBLE")

    def test_preconfigured_snapshot_vs_batch_not_register_strawman(self):
        # Same 1000 observations/s/node, eight nodes; snapshots are push,
        # not separately polled registers. Each observation is 16 bytes and each
        # Ethernet payload has a 16-byte common header. Sampling begins at 0;
        # the first ten-sample batch can be released at 9 ms, with no prehistory.
        baseline = wire_budget([TrafficFlow("snapshot_push", 32, 1000,
                                           node_count=8, phase_s=0)], 1)
        candidate = wire_budget([TrafficFlow("batch_10_samples", 176, 100,
                                            node_count=8, phase_s="9/1000"),
                                 TrafficFlow("descriptor", 32, 1, node_count=8, phase_s=0),
                                 TrafficFlow("descriptor_ack", 16, 1, node_count=8, phase_s=0)], 1)
        self.assertEqual(baseline["total_wire_bytes"] * 8, 5_376_000)
        self.assertEqual(candidate["total_wire_bytes"] * 8, 1_380_352)
        self.assertEqual(candidate["flows"][0]["events_per_node"], 100)
        self.assertEqual(baseline["sustained_bits_per_second"], "5376000")
        self.assertEqual(candidate["sustained_bits_per_second"], "1380352")
        self.assertEqual(collection_delay_us(1000, 10), 9000)
        self.assertFalse(candidate["schedulability_proved"])

    def test_reject_bad_units_and_domains(self):
        with self.assertRaises(TypeError):
            ram_budget({"buffers": 1})
        for function in (lambda: core_budget(100_000_000, 0),
                         lambda: core_budget(True, 1000),
                         lambda: core_budget(48_000_000, 1000, target_wcet_cycles=1.5),
                         lambda: core_budget(48_000_000, 1000, reserved_cycles_per_period=True),
                         lambda: core_budget(48_000_000, 1000, core_available=1),
                         lambda: ram_budget({"bad": -1}, capacity_bytes=65_536, reserved_bytes=0),
                         lambda: ram_budget({"buffers": 0}, capacity_bytes=65_536, reserved_bytes=1.0),
                         lambda: periodic_count(1.0, 10, 0),
                         lambda: periodic_count(1, 10, -1),
                         lambda: TrafficFlow("oversized", 1501, 1),
                         lambda: TrafficFlow("zero_nodes", 1, 1, node_count=0),
                         lambda: wire_budget([], 0),
                         lambda: collection_delay_us(1000, 0)):
            with self.assertRaises(ValueError):
                function()


if __name__ == "__main__":
    unittest.main()
