"""Public CI boundaries and exact-target coverage; no network or vendor tools."""
from pathlib import Path
import re
import unittest
import yaml

ROOT = Path(__file__).resolve().parents[2]
WORKFLOWS = ROOT / ".github/workflows"

class UniqueKeyLoader(yaml.SafeLoader):
    def construct_mapping(self, node, deep=False):
        result = {}
        for key_node, value_node in node.value:
            key = self.construct_object(key_node, deep=deep)
            if key in result:
                raise ValueError(f"duplicate YAML key: {key}")
            result[key] = self.construct_object(value_node, deep=deep)
        return result

def read(path):
    return yaml.load(path.read_text(encoding="utf-8"), Loader=UniqueKeyLoader)

class PublicWorkflowTests(unittest.TestCase):
    def test_untrusted_events_use_hosted_read_only_checks(self):
        paths = list(WORKFLOWS.glob("*.yml"))
        self.assertTrue(paths)
        for path in paths:
            workflow = read(path)
            with self.subTest(workflow=path.name):
                self.assertEqual(workflow["permissions"], {"contents": "read"})
                self.assertNotIn("pull_request_target", workflow["on"])
                self.assertNotIn("secrets.", path.read_text())
                for job in workflow["jobs"].values():
                    if path.name != "first-preview-release.yml":
                        self.assertEqual(job.get("permissions", workflow["permissions"]), {"contents": "read"})
                    self.assertNotIn("self-hosted", str(job.get("runs-on", "")))
                    self.assertFalse(job.get("continue-on-error", False))
                    self.assertTrue(job.get("steps"))
                    for step in job["steps"]:
                        self.assertEqual(int("run" in step) + int("uses" in step), 1)
                        self.assertFalse(step.get("continue-on-error", False))
                        if "uses" in step:
                            self.assertRegex(step["uses"], r"@[0-9a-f]{40}$")
                        if step.get("uses", "").startswith("actions/checkout@"):
                            self.assertIs(step["with"]["persist-credentials"], False)
                        if step.get("uses", "").startswith("actions/upload-artifact@"):
                            for item in step["with"]["path"].splitlines():
                                self.assertTrue(item.endswith("-evidence.json"), item)
    def test_host_matrix_and_public_regressions(self):
        value = read(WORKFLOWS / "host.yml")
        self.assertIsNone(value["on"]["pull_request"])
        job = value["jobs"]["portable"]
        self.assertEqual(set(job["strategy"]["matrix"]["os"]), {"ubuntu-24.04", "windows-2025"})
        commands = "\n".join(step.get("run", "") for step in job["steps"])
        for expected in ["tools/mcu.py smoke", "tools/verify_normal_port_extender.py",
                         "-s tests/migration_accelerator", "-s tests/release", "-s tests/ci",
                         "run_trials.py --check"]:
            self.assertIn(expected, commands)
    def test_all_six_vendor_targets_remain_enabled(self):
        value = read(WORKFLOWS / "vendor.yml")
        self.assertIn("pull_request", value["on"])
        targets = value["jobs"]["exact-target"]["strategy"]["matrix"]["target"]
        self.assertCountEqual(targets, ["q35", "ck", "ak", "jh", "mc", "gc"])
        text = (WORKFLOWS / "vendor.yml").read_text()
        self.assertNotIn("actions/cache@", text)
        self.assertIn('tools/mcu.py gate "$TARGET"', text)
    def test_known_experimental_resource_failure_is_not_silenced(self):
        value = read(WORKFLOWS / "cpu-less-resource.yml")
        self.assertEqual(set(value["on"]), {"workflow_dispatch"})
        job = value["jobs"]["resource-screen"]
        commands = "\n".join(step.get("run", "") for step in job["steps"])
        self.assertIn("--run-yosys", commands)
        self.assertNotIn("|| true", commands)
    def test_one_time_release_is_not_a_privileged_pr_workflow(self):
        path = WORKFLOWS / "first-preview-release.yml"
        workflow = read(path)
        self.assertEqual(workflow["on"], {"push": {"branches": ["main"], "paths": [".github/workflows/first-preview-release.yml"]}})
        gate, publish = workflow["jobs"]["gate"], workflow["jobs"]["publish"]
        self.assertIn("github.repository == 'nekonoe41/OpenPeripheralCore'", gate["if"])
        self.assertIn("github.ref == 'refs/heads/main'", gate["if"])
        self.assertIn("github.event.before == '485670d7f31134f97ecfe5e3d0cb3ef4811fbfca'", gate["if"])
        self.assertIn("github.event.head_commit.message == 'Prepare OpenPeripheralCore v0.1.0 public preview'", gate["if"])
        self.assertEqual(gate["permissions"], {"actions": "read", "contents": "read"})
        self.assertEqual(publish["permissions"], {"contents": "write"})
        self.assertEqual(publish["needs"], "gate")
        for job in (gate, publish):
            self.assertTrue(all("run" in step and "uses" not in step for step in job["steps"]))
        commands = "\n".join(step["run"] for step in gate["steps"])
        self.assertIn('for workflow in host.yml vendor.yml', commands)
        self.assertIn('head_sha=$GITHUB_SHA', commands)
        commands = "\n".join(step["run"] for step in publish["steps"])
        self.assertIn('gh release create v0.1.0', commands)
        self.assertIn('--target "$GITHUB_SHA"', commands)
        self.assertIn('--prerelease', commands)
        self.assertIn('refusing to overwrite', commands)

    def test_duplicate_keys_rejected(self):
        with self.assertRaises(ValueError):
            yaml.load("steps: []\nsteps: []\n", Loader=UniqueKeyLoader)

if __name__ == "__main__":
    unittest.main()
