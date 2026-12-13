"""Filesystem-only tests for visible-selector staging and rollback."""

import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from scripts.build_jumpdrive_native_selector import JUMPDRIVE_SHA256
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_pinephone_visible_selector import router_command
from scripts.stage_pinephone_visible_selector import stage_files


def sha(data):
    return hashlib.sha256(data).hexdigest()


class StagePinePhoneVisibleSelectorTests(unittest.TestCase):
    def test_reserved_os_mount_blocks_selector_staging(self):
        import scripts.stage_pinephone_visible_selector as stager
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            emmc, sd = root / "synthetic-emmc", root / "synthetic-sd"
            for device, numbers in ((emmc, (1, 2, 3, 4, 5)), (sd, (1,))):
                for number in numbers:
                    Path(str(device) + f"-part{number}").touch()
            for number in (4, 5):
                with self.subTest(partition=number):
                    def mounted(command, **kwargs):
                        return Mock(stdout="/synthetic/reserved\n" if command[-1].endswith(f"-part{number}") else "")
                    with patch.object(stager, "HOST_EMMC", emmc), \
                         patch.object(stager, "HOST_SD", sd), \
                         patch.object(stager, "mounted_source", side_effect=[Path(str(emmc) + "-part3"), Path(str(sd) + "-part1")]), \
                         patch.object(stager.subprocess, "run", side_effect=mounted):
                        with self.assertRaisesRegex(ValueError, f"partition {number} is mounted"):
                            stager.verify_media(root, root)

    def test_legacy_gpt_without_reserved_entries_still_passes_mount_guard(self):
        import scripts.stage_pinephone_visible_selector as stager
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            emmc, sd = root / "synthetic-emmc", root / "synthetic-sd"
            for device, numbers in ((emmc, (1, 2, 3)), (sd, (1,))):
                for number in numbers:
                    Path(str(device) + f"-part{number}").touch()
            with patch.object(stager, "HOST_EMMC", emmc), \
                 patch.object(stager, "HOST_SD", sd), \
                 patch.object(stager, "mounted_source", side_effect=[Path(str(emmc) + "-part3"), Path(str(sd) + "-part1")]), \
                 patch.object(stager.subprocess, "run", return_value=Mock(stdout="")) as check:
                stager.verify_media(root, root)
                self.assertEqual(check.call_count, 2)

    def fixture(self, root):
        mount, sd, bundle = root / "AHVBOOT", root / "SD", root / "bundle"
        mount.mkdir(); sd.mkdir(); bundle.mkdir()
        jumpdrive = b"reviewed-jumpdrive"
        fit = b"exact-fit"
        (sd / "boot.scr").write_bytes(b"old-router")
        (sd / "boot.jumpdrive.scr").write_bytes(jumpdrive)
        profiles = {
            "iphone313": ("/profiles/iphone313/native.guarded.scr", b"three"),
            "m68ap": ("/profiles/m68ap/native.guarded.scr", b"m68"),
            "n45": ("/native/native.guarded.scr", b"n45"),
        }
        report_profiles = {}
        for name, (relative, data) in profiles.items():
            path = mount / relative.lstrip("/")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            report_profiles[name] = {"path": relative, "bytes": len(data),
                                     "sha256": sha(data)}
        router = legacy_script(router_command(
            "echo reviewed Jumpdrive\n", len(fit),
            {"3": len(profiles["iphone313"][1]),
             "M": len(profiles["m68ap"][1]),
             "N": len(profiles["n45"][1])}))
        report = {"router_sha256": sha(router), "fit_sha256": sha(fit),
                  "jumpdrive_sha256": sha(jumpdrive), "profiles": report_profiles,
                  "storage_written": False, "physical_executed": False}
        (bundle / "boot.selector.scr").write_bytes(router)
        (bundle / "applehv-selector.itb").write_bytes(fit)
        (bundle / "report.json").write_text(json.dumps(report))
        return mount, sd, bundle

    def test_stages_only_declared_files_and_preserves_rollback(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            mount, sd, bundle = self.fixture(root)
            # The production hash is fixed; adapt the local fixture module value
            # by using the real reviewed blob from the repository is unnecessary.
            import scripts.stage_pinephone_visible_selector as stager
            old = stager.JUMPDRIVE_SHA256
            stager.JUMPDRIVE_SHA256 = sha(b"reviewed-jumpdrive")
            try:
                result = stage_files(bundle, mount, sd, root / "backup")
            finally:
                stager.JUMPDRIVE_SHA256 = old
            self.assertTrue(result["passed"])
            self.assertEqual((sd / "boot.scr").read_bytes(),
                             (bundle / "boot.selector.scr").read_bytes())
            self.assertEqual((mount / "selector/applehv-selector.itb").read_bytes(),
                             b"exact-fit")
            self.assertEqual((root / "backup/boot.scr").read_bytes(), b"old-router")
            self.assertEqual((mount / "native/native.guarded.scr").read_bytes(), b"n45")

    def test_rejects_changed_live_profile_before_backup_or_write(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            mount, sd, bundle = self.fixture(root)
            import scripts.stage_pinephone_visible_selector as stager
            old = stager.JUMPDRIVE_SHA256
            stager.JUMPDRIVE_SHA256 = sha(b"reviewed-jumpdrive")
            (mount / "native/native.guarded.scr").write_bytes(b"changed")
            try:
                with self.assertRaisesRegex(ValueError, "live profile differs"):
                    stage_files(bundle, mount, sd, root / "backup")
            finally:
                stager.JUMPDRIVE_SHA256 = old
            self.assertFalse((root / "backup").exists())
            self.assertEqual((sd / "boot.scr").read_bytes(), b"old-router")

    def test_rejects_incomplete_profile_report_before_write(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            mount, sd, bundle = self.fixture(root)
            import scripts.stage_pinephone_visible_selector as stager
            old = stager.JUMPDRIVE_SHA256
            stager.JUMPDRIVE_SHA256 = sha(b"reviewed-jumpdrive")
            report_path = bundle / "report.json"
            report = json.loads(report_path.read_text())
            del report["profiles"]["n45"]
            report_path.write_text(json.dumps(report))
            try:
                with self.assertRaisesRegex(ValueError, "all exact profiles"):
                    stage_files(bundle, mount, sd, root / "backup")
            finally:
                stager.JUMPDRIVE_SHA256 = old
            self.assertFalse((root / "backup").exists())
            self.assertEqual((sd / "boot.scr").read_bytes(), b"old-router")


if __name__ == "__main__":
    unittest.main()
