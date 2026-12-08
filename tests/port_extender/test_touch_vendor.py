"""Asset materialization safety with synthetic, non-vendor test archives."""
import io
import json
import pathlib
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
import prepare_touch_vendor as vendor


def archive(entries):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w:gz") as tar:
        for name, data, kind in entries:
            entry = tarfile.TarInfo(name)
            entry.type = kind
            entry.size = len(data)
            tar.addfile(entry, io.BytesIO(data))
    return out.getvalue()


class VendorInputTests(unittest.TestCase):
    def test_license_gate_and_pinned_hash_precede_writes(self):
        with tempfile.TemporaryDirectory() as temp:
            output = pathlib.Path(temp) / "vendor"
            for accepted in (False, True):
                with self.assertRaises(ValueError):
                    vendor.prepare(b"untrusted", output, accepted)
                self.assertFalse(output.exists())

    def test_traversal_aliases_links_and_duplicate_members_rejected(self):
        for name, kind in (("../escape", tarfile.REGTYPE), ("package/../escape", tarfile.REGTYPE),
                           ("/package/escape", tarfile.REGTYPE), ("package//alias", tarfile.REGTYPE),
                           ("package/link", tarfile.SYMTYPE), ("package/device", tarfile.CHRTYPE)):
            with self.subTest(name=name), self.assertRaises(ValueError):
                vendor.members(archive([(name, b"", kind)]))
        with self.assertRaises(ValueError):
            vendor.members(archive([("package/file", b"a", tarfile.REGTYPE),
                                    ("package/file", b"b", tarfile.REGTYPE)]))

    def test_materialization_is_repeatable_and_modified_inputs_are_rejected(self):
        license_data = b"synthetic fixture only"
        package = json.dumps({"name": "@mchp-mcc/touch-library", "version": "4.4.0"}).encode()
        data = archive([("package/LICENSE.txt", license_data, tarfile.REGTYPE),
                        ("package/package.json", package, tarfile.REGTYPE),
                        ("package/input.h", b"test data only", tarfile.REGTYPE)])
        with tempfile.TemporaryDirectory() as temp, \
                patch.object(vendor, "ARCHIVE_SHA256", vendor.digest(data)), \
                patch.object(vendor, "LICENSE_SHA256", vendor.digest(license_data)):
            output = pathlib.Path(temp) / "vendor"
            materialized = vendor.prepare(data, output, True)
            self.assertEqual(vendor.prepare(data, output, True), materialized)
            (materialized / "input.h").write_bytes(b"changed")
            with self.assertRaises(ValueError):
                vendor.prepare(data, output, True)
            self.assertEqual((materialized / "input.h").read_bytes(), b"changed")


if __name__ == "__main__":
    unittest.main()
