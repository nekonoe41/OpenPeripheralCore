"""Independent regressions for journal durability and evaluation proof closure."""
import json
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import normal_port_extender_eval as host
import package_normal_port_extender_eval as pack
import test_eval_package as package_fixtures


class JournalDurabilityReview(unittest.TestCase):
    @unittest.skipUnless(os.name == "posix", "directory fsync is POSIX-specific")
    def test_first_reservation_syncs_created_directory_entries(self):
        with tempfile.TemporaryDirectory() as temp:
            journal = Path(temp) / "new-state" / "sessions.txt"
            synced_directories = set()
            original_fsync = host.os.fsync

            def fsync(fd):
                info = host.os.fstat(fd)
                if stat.S_ISDIR(info.st_mode):
                    synced_directories.add((info.st_dev, info.st_ino))
                return original_fsync(fd)

            with patch.object(host.os, "fsync", side_effect=fsync):
                self.assertEqual(host.reserve_session(journal), 1)
            # The journal name and its newly created parent both need durable
            # directory entries before their first session can be transmitted.
            for directory in (journal.parent, journal.parent.parent):
                info = directory.stat()
                self.assertIn((info.st_dev, info.st_ino), synced_directories)

    @unittest.skipUnless(os.name == "posix", "directory fsync is POSIX-specific")
    def test_directory_sync_failure_never_returns_a_session(self):
        with tempfile.TemporaryDirectory() as temp:
            journal = Path(temp) / "sessions.txt"
            original_fsync = host.os.fsync

            def fsync(fd):
                if stat.S_ISDIR(host.os.fstat(fd).st_mode):
                    raise OSError("directory flush failed")
                return original_fsync(fd)

            with patch.object(host.os, "fsync", side_effect=fsync):
                with self.assertRaises(OSError):
                    host.reserve_session(journal)


class EvaluationProofReview(unittest.TestCase):
    def test_every_shipped_source_requires_its_build_inventory_entry(self):
        for omitted in ("tools/normal_port_extender_frame.py",
                        "experimental/normal-port-extender/requirements-eval.txt",
                        "experimental/normal-port-extender/EVALUATION_JA.md",
                        pack.BOARDS["mc-eval"][2]):
            with self.subTest(omitted=omitted), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                inputs = package_fixtures.PackageTests().fixture(root)
                for key in pack.BOARDS:
                    path = inputs / key / "build-evidence.json"
                    data = json.loads(path.read_text())
                    data["source_inventory"] = [entry for entry in data["source_inventory"]
                                                if entry["path"] != omitted]
                    path.write_text(json.dumps(data))
                (root / omitted).write_bytes(b"changed without source proof\n")
                with self.assertRaises(ValueError):
                    pack.package(inputs, root / "evaluation.zip", package_fixtures.HEAD, root)


if __name__ == "__main__":
    unittest.main()
