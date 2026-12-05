#!/usr/bin/env python3
from __future__ import annotations

import copy
import json
import pathlib
import random
import sys
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import q35_true_cpu_less_r3_model as m  # noqa: E402
import build_q35_true_cpu_less_r3_flashable as flashable  # noqa: E402
import verify_q35_true_cpu_less_r3 as verifier  # noqa: E402


class TrueCpuLessR3FinalTests(unittest.TestCase):
    def test_known_vector(self) -> None:
        self.assertEqual(
            m.encode_command(1, 0xA5, 0x80, output_enable=True),
            bytes.fromhex("A5 01 01 A5 80 02 00 5A"),
        )

    def test_delayed_response_and_safe_enable(self) -> None:
        state = m.HardwareState()
        result = state.transact(
            m.encode_command(0x11, 0xA5, 0x80, output_enable=True)
        )
        self.assertEqual(result.disposition, m.Disposition.ACCEPTED)
        self.assertEqual(
            m.decode_response(result.response_before_command)["ack_sequence"],
            0xFF,
        )
        self.assertEqual(state.ack_sequence, 0x11)
        self.assertEqual(state.logical_output_image(), 0xA5)
        self.assertTrue(state.output_enabled)
        self.assertTrue(state.lease_active)

    def test_invalid_or_wrong_version_never_commits(self) -> None:
        state = m.HardwareState()
        state.transact(m.encode_command(1, 0x12, 0x34, output_enable=True))
        before = copy.deepcopy(state)

        wrong = bytearray(m.encode_command(2, 0xA5, 0x80, output_enable=True))
        wrong[5] = 1
        wrong[7] = m.crc8(wrong[:7])
        result = state.transact(bytes(wrong))
        self.assertEqual(result.disposition, m.Disposition.REJECTED_MALFORMED)
        self.assertEqual(state.ack_sequence, before.ack_sequence)
        self.assertEqual(state.accepted_gpio, before.accepted_gpio)
        self.assertEqual(state.accepted_pwm, before.accepted_pwm)
        self.assertEqual(state.lease_active, before.lease_active)

        bad_crc = bytearray(m.encode_command(3, 0x55, 0x66, output_enable=True))
        bad_crc[7] ^= 1
        state.transact(bytes(bad_crc))
        self.assertEqual(state.ack_sequence, before.ack_sequence)
        self.assertEqual(state.accepted_gpio, before.accepted_gpio)
        self.assertEqual(state.accepted_pwm, before.accepted_pwm)

    def test_short_long_recover_at_next_ss(self) -> None:
        state = m.HardwareState()
        command = m.encode_command(0x42, 0x3C, 0x7F, output_enable=True)
        state.transact(command[:4], observed_bits=32)
        state.transact(command + b"\x00", observed_bits=72)
        self.assertEqual(state.ack_sequence, 0xFF)
        self.assertEqual(state.transact(command).disposition, m.Disposition.ACCEPTED)
        self.assertEqual(state.ack_sequence, 0x42)
        self.assertEqual(state.accepted_gpio, 0x3C)

    def test_pwm_busy_has_no_partial_side_effect(self) -> None:
        state = m.HardwareState()
        state.transact(m.encode_command(1, 0x10, 0x20, output_enable=True))
        state.transact(m.encode_command(2, 0x11, 0x30, output_enable=True))
        self.assertTrue(state.pwm_busy)
        before = copy.deepcopy(state)
        result = state.transact(
            m.encode_command(3, 0x99, 0x40, output_enable=True)
        )
        self.assertEqual(result.disposition, m.Disposition.REJECTED_PWM_BUSY)
        self.assertEqual(state.ack_sequence, before.ack_sequence)
        self.assertEqual(state.accepted_gpio, before.accepted_gpio)
        self.assertEqual(state.accepted_pwm, before.accepted_pwm)
        state.pwm_apply_complete()
        self.assertEqual(
            state.transact(
                m.encode_command(3, 0x99, 0x40, output_enable=True)
            ).disposition,
            m.Disposition.ACCEPTED,
        )

    def test_timeout_priority_and_safe_state(self) -> None:
        state = m.HardwareState()
        state.transact(m.encode_command(1, 0x10, 0x20, output_enable=True))
        state.timeout()
        self.assertEqual(state.logical_output_image(), 0)
        self.assertFalse(state.output_enabled)
        self.assertTrue(state.lease_expired_sticky)

        result = state.transact(
            m.encode_command(2, 0xA5, 0x80, output_enable=True),
            timeout_coincident=True,
        )
        self.assertEqual(result.disposition, m.Disposition.ACCEPTED)
        self.assertTrue(state.output_enabled)
        self.assertTrue(state.lease_active)
        self.assertEqual(state.ack_sequence, 2)
        self.assertEqual(state.logical_output_image(), 0xA5)

    def test_pwm_done_coincident_allows_next_update(self) -> None:
        state = m.HardwareState()
        state.transact(m.encode_command(1, 0x10, 0x20, output_enable=True))
        state.transact(m.encode_command(2, 0x11, 0x30, output_enable=True))
        self.assertTrue(state.pwm_busy)
        result = state.transact(
            m.encode_command(3, 0x12, 0x40, output_enable=True),
            pwm_apply_complete_coincident=True,
        )
        self.assertEqual(result.disposition, m.Disposition.ACCEPTED)
        self.assertEqual(state.accepted_pwm, 0x40)
        self.assertTrue(state.pwm_busy)

    def test_adc_and_response_crc(self) -> None:
        state = m.HardwareState()
        state.adc_complete(0x234)
        response = state.response()
        decoded = m.decode_response(response)
        self.assertEqual(decoded["adc_result"], 0x234)
        self.assertTrue(decoded["status"] & m.STATUS_ADC_VALID)

    def test_random_invalid_corpus_is_fail_closed(self) -> None:
        rng = random.Random(0x1835_0303)
        baseline = m.HardwareState()
        baseline.transact(m.encode_command(0x77, 0x5A, 0x81, output_enable=True))
        checked = 0
        for _ in range(20_000):
            wire = bytes(rng.randrange(256) for _ in range(8))
            bits = rng.choice((0, 8, 16, 24, 32, 40, 48, 56, 63, 64, 65, 72, 80))
            if m.validate_command(wire, observed_bits=bits) is None:
                continue
            state = copy.deepcopy(baseline)
            before = copy.deepcopy(state)
            state.transact(wire, observed_bits=bits)
            self.assertEqual(state.ack_sequence, before.ack_sequence)
            self.assertEqual(state.accepted_gpio, before.accepted_gpio)
            self.assertEqual(state.accepted_pwm, before.accepted_pwm)
            self.assertEqual(state.output_enabled, before.output_enabled)
            self.assertEqual(state.lease_active, before.lease_active)
            checked += 1
        self.assertGreater(checked, 19_000)

    def test_flashable_builder_rejects_unresolved_and_invalid_route(self) -> None:
        authority = json.loads(flashable.AUTHORITY.read_text(encoding="utf-8"))
        authority["deployment_gate"].update(
            status="EXACT_CLB_DEVICE_IMAGE_VERIFIED", flashable_hex_authorized=True
        )
        with tempfile.TemporaryDirectory() as temporary:
            directory = pathlib.Path(temporary)
            source, header, provenance, authority_path = [
                directory / name for name in ("generated.c", "generated.h", "provenance.json", "authority.json")
            ]
            for path in (source, header, provenance):
                path.write_text("{}", encoding="utf-8")
            cases = [
                authority["silicon_constraints"]["mosi_routing"],
                {"status": "VERIFIED_EXACT_DEVICE", "route": "RB0_VIA_CLBINxPPS"},
                {"status": "VERIFIED_EXACT_DEVICE", "route": "RB0_VIA_CLBINxPPS_REQUIRED"},
            ]
            for routing in cases:
                with self.subTest(routing=routing):
                    authority["silicon_constraints"]["mosi_routing"] = routing
                    authority_path.write_text(json.dumps(authority), encoding="utf-8")
                    with mock.patch.multiple(flashable, GENERATED_C=source, GENERATED_H=header,
                                             PROVENANCE=provenance, AUTHORITY=authority_path), \
                            mock.patch.object(flashable.subprocess, "run") as compiler:
                        with self.assertRaisesRegex(SystemExit, "routing is unresolved|cannot connect directly"):
                            flashable.main()
                        compiler.assert_not_called()

    def test_provenance_rejects_invalid_route_despite_matching_hashes(self) -> None:
        authority = json.loads(flashable.AUTHORITY.read_text(encoding="utf-8"))
        authority["silicon_constraints"]["mosi_routing"] = {
            "status": "VERIFIED_EXACT_DEVICE", "route": "RB0_VIA_CLBINxPPS"
        }
        with tempfile.TemporaryDirectory() as temporary:
            directory = pathlib.Path(temporary)
            source, header, provenance = [directory / name for name in ("generated.c", "generated.h", "provenance.json")]
            source.write_text("/* test fixture */", encoding="utf-8")
            header.write_text("/* test fixture */", encoding="utf-8")
            provenance.write_text(json.dumps({
                "target": "PIC18F56Q35", "generator_vendor": "Microchip Technology Inc.",
                "generator_name": "CLB Synthesizer", "generated_source_sha256": verifier.sha256(source),
                "generated_header_sha256": verifier.sha256(header), "engine_rtl_sha256": verifier.sha256(verifier.ENGINE),
                "mosi_route": "RB0_VIA_CLBINxPPS",
            }), encoding="utf-8")
            checks = []
            with mock.patch.multiple(verifier, GENERATED_C=source, GENERATED_H=header, PROVENANCE=provenance):
                verifier.validate_provenance(checks, authority)
            self.assertEqual([name for name, passed in checks if not passed],
                             ["generated input matches reviewed exact-device MOSI route"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
