"""Independent vendor-build provenance regressions; never execute vendor code."""
import hashlib
import json
import os
import pathlib
import sys
import tempfile
import unittest
import zipfile
from unittest.mock import patch

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
import build_normal_port_extender as build
import prepare_touch_vendor as vendor
import package_normal_port_extender_eval as package
import test_eval_package as fixtures


class TouchBuildProvenanceTests(unittest.TestCase):
    def fixture(self, folder):
        root = pathlib.Path(folder) / "package"
        entries = []
        for relative in (
            "output/files/lib/dspic/acq/qtm_acq_dspic33ak_mp_0x0051.X.a",
            "output/files/lib/dspic/touch_key/qtm_touch_key_dspic33akmp_0x0002.X.a",
            "output/files/api/dspic/common/fixture.h",
        ):
            path = root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"Synthetic test fixture, never linked as firmware\n")
            entries.append({"path": "package/" + relative,
                            "sha256": build.sha256(path), "size": path.stat().st_size})
        metadata = {"archive_sha256": vendor.ARCHIVE_SHA256,
                    "license_sha256": vendor.LICENSE_SHA256, "files": entries}
        data = (json.dumps(metadata, indent=2) + "\n").encode("utf-8")
        (root.parent / "vendor-input-evidence.json").write_bytes(data)
        return root, hashlib.sha256(data).hexdigest()

    def test_self_certified_vendor_inventory_is_rejected(self):
        # Previously, repeating official archive/license digests in a mutable
        # manifest allowed arbitrary replacement assets to certify themselves.
        with tempfile.TemporaryDirectory() as temporary:
            root, _ = self.fixture(temporary)
            with patch.dict(os.environ, {"TOUCH_VENDOR_ROOT": str(root)}):
                with self.assertRaisesRegex(SystemExit, "inventory"):
                    build.touch_inputs(build.TARGETS["ak512-touch-buttons"],
                                       pathlib.Path(temporary) / "out")

    def test_changed_asset_rejected_with_trusted_inventory(self):
        with tempfile.TemporaryDirectory() as temporary:
            root, digest = self.fixture(temporary)
            with patch.dict(os.environ, {"TOUCH_VENDOR_ROOT": str(root)}), \
                    patch.object(vendor, "INVENTORY_SHA256", digest):
                _, libraries, proof = build.touch_inputs(
                    build.TARGETS["ak512-touch-buttons"], pathlib.Path(temporary) / "out")
                self.assertEqual(len(libraries), 2)
                self.assertEqual(proof["redistribution"], "GENERAL_RIGHTS_NOT_ASSERTED")
                self.assertEqual(proof["raw_vendor_inputs"], "LOCAL_BUILD_INPUTS_ONLY")
                libraries[0].write_bytes(b"Changed after materialization")
                with self.assertRaisesRegex(SystemExit, "modified/missing"):
                    build.touch_inputs(build.TARGETS["ak512-touch-buttons"],
                                       pathlib.Path(temporary) / "out")

    def test_unpinned_include_file_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            root, digest = self.fixture(temporary)
            (root / "output/files/api/dspic/common/unpinned.h").write_bytes(b"untrusted")
            with patch.dict(os.environ, {"TOUCH_VENDOR_ROOT": str(root)}), \
                    patch.object(vendor, "INVENTORY_SHA256", digest):
                with self.assertRaisesRegex(SystemExit, "modified/missing"):
                    build.touch_inputs(build.TARGETS["ak512-touch-buttons"],
                                       pathlib.Path(temporary) / "out")


class PublicTouchBoundaryTests(unittest.TestCase):
    def test_vendor_linked_images_are_outside_public_evaluation_package(self):
        self.assertFalse(any("-touch-" in key for key in package.BOARDS))
        sources = package.packaged_sources()
        self.assertIn("LICENSE", sources)
        self.assertIn("NOTICE", sources)


if __name__ == "__main__":
    unittest.main()
