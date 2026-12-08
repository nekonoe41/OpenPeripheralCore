import random
import unittest

from tof_reference import CorrelationPlan, correlate_streaming


def literal_correlations(template, capture, bits):
    """Independent finite oracle: rectangular windows, then final saturation."""
    low, high = -(2 ** (bits - 1)), 2 ** (bits - 1) - 1
    values, saturated = [], False
    for start in range(max(0, len(capture) - len(template) + 1)):
        acc = 0
        for offset in range(len(template)):
            acc += template[offset] * capture[start + offset]
        saturated |= acc < low or acc > high
        values.append(low if acc < low else high if acc > high else acc)
    return tuple(values), saturated


class ToFTests(unittest.TestCase):
    def test_all_correlations_independent_random_extreme_oracle(self):
        rng = random.Random(41208)
        for width in [1, 2, 3, 8, 31]:
            for count in [0, width - 1, width, width + 1, 97]:
                for bits in [8, 32, 64]:
                    template = tuple(rng.randint(-32768, 32767) for _ in range(width))
                    capture = tuple(rng.choice([-32768, 32767, rng.randint(-32768, 32767)])
                                    for _ in range(count))
                    plan = CorrelationPlan(template, threshold=17, output_bits=bits)
                    expected, saturated = literal_correlations(template, capture, bits)
                    candidate = correlate_streaming(plan, iter(capture))
                    with self.subTest(width=width, count=count, bits=bits):
                        self.assertEqual(candidate.correlations, expected)
                        self.assertEqual(candidate.saturated, saturated)
                        if expected:
                            peak = max(range(len(expected)), key=lambda i: abs(expected[i]))
                            self.assertEqual(candidate.peak_index, peak)
                            self.assertEqual(candidate.peak_value, expected[peak])
                            self.assertEqual(candidate.peak_strength, abs(expected[peak]))
                            self.assertEqual(candidate.valid, not saturated and abs(expected[peak]) >= 17)

    def test_earliest_tie_negative_and_multiple_echoes(self):
        plan = CorrelationPlan((1,), threshold=5)
        capture = (0, -7, 0, 7, -6, 0)
        result = correlate_streaming(plan, capture)
        self.assertEqual(result.correlations, capture)
        self.assertEqual((result.peak_index, result.peak_value, result.peak_strength), (1, -7, 7))
        self.assertTrue(result.valid)

    def test_first_and_last_complete_window_are_not_pruned(self):
        plan = CorrelationPlan((1, -1), threshold=1)
        first = (10, -10, 0, 0, 0)
        last = (0, 0, 0, 10, -10)
        self.assertEqual(correlate_streaming(plan, first).peak_index, 0)
        self.assertEqual(correlate_streaming(plan, last).peak_index, 3)
        # A new stronger early echo is not excluded by a previous late peak.
        self.assertEqual(correlate_streaming(plan, (20, -20, 0, 10, -10)).peak_index, 0)

    def test_no_signal_threshold_and_short_capture(self):
        plan = CorrelationPlan((1, -1), threshold=5)
        no_signal = correlate_streaming(plan, (0, 0, 0))
        self.assertEqual(no_signal.invalid_reason, "BELOW_THRESHOLD")
        self.assertEqual(no_signal.peak_index, 0)
        self.assertEqual(correlate_streaming(plan, (5, 0)).invalid_reason, None)
        self.assertEqual(correlate_streaming(plan, (4, 0)).invalid_reason, "BELOW_THRESHOLD")
        for capture in [(), (1,)]:
            result = correlate_streaming(plan, capture)
            self.assertEqual(result.invalid_reason, "INSUFFICIENT_SAMPLES")
            self.assertIsNone(result.peak_index)
            self.assertIsNone(result.peak_value)
            self.assertEqual(result.correlations, ())

    def test_saturation_only_after_complete_dot_product(self):
        plan = CorrelationPlan((32767, -32767), output_bits=16)
        # Intermediate narrowing would give -1; the defined final sum is zero.
        result = correlate_streaming(plan, (32767, 32767))
        self.assertEqual(result.correlations, (0,))
        self.assertFalse(result.saturated)
        result = correlate_streaming(CorrelationPlan((32767,), output_bits=16), (32767, -32768))
        self.assertEqual(result.correlations, (32767, -32768))
        self.assertEqual((result.peak_index, result.peak_strength), (1, 32768))
        self.assertEqual(result.invalid_reason, "SATURATED")
        self.assertEqual(CorrelationPlan((-32768, 32767)).max_accumulator_abs,
                         32768 * (32768 + 32767))

    def test_template_reuse_does_not_cache_capture_results(self):
        plan = CorrelationPlan((1, -2, 1))
        first = correlate_streaming(plan, (1, 0, 0))
        second = correlate_streaming(plan, (0, 1, 0))
        self.assertEqual(first.correlations, (1,))
        self.assertEqual(second.correlations, (-2,))
        self.assertEqual(correlate_streaming(plan, (1, 0, 0)), first)
        replacement = CorrelationPlan((1, -3, 1))
        self.assertEqual(correlate_streaming(replacement, (0, 1, 0)).correlations, (-3,))

    def test_input_contracts(self):
        for template in [(), (0, 0), (True,), (1.0,), (32768,), (-32769,)]:
            with self.assertRaises(ValueError):
                CorrelationPlan(template)
        for threshold in [0, -1, True, 1.0, 2**63]:
            with self.assertRaises(ValueError):
                CorrelationPlan((1,), threshold=threshold)
        for bits in [0, 1, 65, True, 16.0]:
            with self.assertRaises(ValueError):
                CorrelationPlan((1,), output_bits=bits)
        plan = CorrelationPlan((1,))
        for capture in [(True,), (1.0,), (32768,), (-32769,)]:
            with self.assertRaises(ValueError):
                correlate_streaming(plan, capture)
        self.assertEqual(correlate_streaming(plan, [1, 2, 3]),
                         correlate_streaming(plan, (1, 2, 3)))


if __name__ == "__main__":
    unittest.main()
