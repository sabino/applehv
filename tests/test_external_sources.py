"""Offline checks for the tracked external-source reconstruction boundary."""

import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from applehv.qemu import lock_data
from scripts.external_source import SourceError, checked_patches, inspect, replay, source


class ExternalSourceTests(unittest.TestCase):
    def test_recorded_integrations_and_qemu_pin(self):
        root = Path(__file__).resolve().parents[1]
        data = json.loads((root / "integrations/sources.json").read_text())
        names = [item["name"] for item in data["sources"]]
        self.assertEqual(len(names), len(set(names)))
        self.assertEqual(len(names), 8)
        for name in names:
            item = source(name)
            self.assertEqual(len(checked_patches(item)), len(item["patches"]))
        qemu = source("qemu-ios")
        self.assertEqual(qemu["base_commit"], lock_data()["commit"])
        self.assertEqual(len(qemu["patches"]), 55)

    def test_replay_matches_tree_and_refuses_changed_patch_or_source(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            checkout = root / "vendor/toy"
            patch_dir = root / "integrations/toy/patches"
            checkout.mkdir(parents=True)
            patch_dir.mkdir(parents=True)

            def git(*args):
                result = subprocess.run(["git", "-C", str(checkout), *args],
                                        text=True, capture_output=True, check=True)
                return result.stdout.strip()

            git("init")
            git("config", "user.name", "Synthetic Author")
            git("config", "user.email", "synthetic@example.invalid")
            (checkout / "source.c").write_text("int value = 1;\n")
            git("add", "source.c")
            git("commit", "-m", "Synthetic base")
            base = git("rev-parse", "HEAD")
            (checkout / "source.c").write_text("int value = 2;\n")
            git("commit", "-am", "Change synthetic value")
            target = git("rev-parse", "HEAD")
            tree = git("rev-parse", "HEAD^{tree}")
            git("format-patch", "-1", "--no-stat", "--no-signature",
                "--output-directory", str(patch_dir))
            patch = next(patch_dir.glob("*.patch"))
            relative = patch.relative_to(root).as_posix()
            lock = {"schema_version": 1, "sources": [{
                "name": "toy", "checkout": "vendor/toy", "repository": "local synthetic",
                "base_commit": base, "recorded_commit": target, "expected_tree": tree,
                "patches": [{"file": relative,
                             "sha256": hashlib.sha256(patch.read_bytes()).hexdigest()}]
            }]}
            (root / "integrations/sources.json").write_text(json.dumps(lock))
            git("reset", "--hard", base)
            item = source("toy", root)
            patches = checked_patches(item, root)
            self.assertTrue(replay(item, patches)["matches_recorded_tree"])
            self.assertEqual(git("branch", "--show-current"), "applehv/replayed")
            self.assertTrue(replay(item, patches)["matches_recorded_tree"])
            (checkout / "source.c").write_text("changed after replay\n")
            with self.assertRaisesRegex(SourceError, "Tracked source changes"):
                inspect(item)
            git("checkout", "--", "source.c")
            patch.write_bytes(patch.read_bytes() + b"\n# changed\n")
            with self.assertRaisesRegex(SourceError, "Patch hash changed"):
                checked_patches(item, root)


if __name__ == "__main__":
    unittest.main()
