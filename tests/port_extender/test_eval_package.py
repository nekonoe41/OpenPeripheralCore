"""Evaluation package rejects wrong board/head and modified source/firmware."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import package_normal_port_extender_eval as pack

HEAD = "1" * 40


class PackageTests(unittest.TestCase):
    def fixture(self, root):
        sources = sorted(set(pack.packaged_sources().values()) | {
            "experimental/normal-port-extender/port_extender.c",
            "tools/build_normal_port_extender.py", "tools/package_normal_port_extender_eval.py"})
        for source in sources:
            path = root / source
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"fixture\n")
        inventory = [{"path": path, "size": 8, "sha256": pack.digest(b"fixture\n")} for path in sources]
        inputs = root / "inputs"
        for key, (device, board, _) in pack.BOARDS.items():
            folder = inputs / key
            folder.mkdir(parents=True)
            artifacts = []
            for suffix in (".hex", ".elf"):
                name = key + "_normal_extender" + suffix
                (folder / name).write_bytes(b"firmware\n")
                artifacts.append({"file": name, "size": 9, "sha256": pack.digest(b"firmware\n")})
            evidence = {"target": device, "source_head": HEAD, "build_result": "PASS",
                        "checkout_commit": HEAD,
                        "evaluation_board": board, "default_board_binding": "CONCRETE_EVALUATION_SAFE_BOOT",
                        "session_mode": "HOST_RESERVED_EVALUATION_SESSION", "physical_hil": "NOT_RUN",
                        "flash_programming": "NOT_RUN", "source_inventory": inventory, "artifacts": artifacts}
            (folder / "build-evidence.json").write_text(json.dumps(evidence))
        return inputs

    def test_closed_package_checksums(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            inputs = self.fixture(root)
            output = pack.package(inputs, root / "evaluation.zip", HEAD, root)
            with zipfile.ZipFile(output) as archive:
                self.assertIsNone(archive.testzip())
                manifest = json.loads(archive.read("evaluation-manifest.json"))
                self.assertEqual(manifest["source_head"], HEAD)
                for item in manifest["files"]:
                    self.assertEqual(pack.digest(archive.read(item["path"])), item["sha256"])
                for row in archive.read("SHA256SUMS").decode().splitlines():
                    digest, name = row.split("  ", 1)
                    self.assertEqual(pack.digest(archive.read(name)), digest)

    def test_wrong_head_source_and_firmware_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            inputs = self.fixture(root)
            with self.assertRaisesRegex(ValueError, "source_head"):
                pack.verify_evidence(inputs / "mc-eval", "mc-eval", "2" * 40, root)
            source = root / "tools/normal_port_extender_eval.py"
            source.write_bytes(b"modified")
            with self.assertRaisesRegex(ValueError, "source mismatch"):
                pack.verify_evidence(inputs / "mc-eval", "mc-eval", HEAD, root)
            source.write_bytes(b"fixture\n")
            (inputs / "mc-eval/mc-eval_normal_extender.hex").write_bytes(b"modified")
            with self.assertRaisesRegex(ValueError, "artifact mismatch"):
                pack.verify_evidence(inputs / "mc-eval", "mc-eval", HEAD, root)

    def test_unbound_board_and_missing_source_proof_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            inputs = self.fixture(root)
            path = inputs / "mc-eval/build-evidence.json"
            data = json.loads(path.read_text())
            data["default_board_binding"] = "UNRESOLVED_FAIL_CLOSED"
            path.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, "default_board_binding"):
                pack.verify_evidence(inputs / "mc-eval", "mc-eval", HEAD, root)
            data["default_board_binding"] = "CONCRETE_EVALUATION_SAFE_BOOT"
            data["source_inventory"] = []
            path.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, "missing source proof"):
                pack.verify_evidence(inputs / "mc-eval", "mc-eval", HEAD, root)


if __name__ == "__main__":
    unittest.main()
