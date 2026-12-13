"""Synthetic AHVBOOT staging; never opens a physical disk."""

import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from scripts import stage_pinephone_native_bundle as staging

digest = staging.digest
stage = staging.stage


class NativeBundleStageTests(unittest.TestCase):
    def profile_fixture(self, root):
        profile = root / "boot/profiles/iphone313"
        profile.mkdir(parents=True)
        native = root / "boot/native"
        native.mkdir()
        (native / "kernel.bin").write_bytes(b"accepted N45 kernel")
        files = []
        for name, old, new in (
                ("policy.bin", b"\x00" * 65536, b"\x01" * 65536),
                ("manifest.json", b'{"version":1}\n', b'{"version":2}\n')):
            (profile / name).write_bytes(old)
            candidate = root / (name + ".candidate")
            candidate.write_bytes(new)
            files.append({"name": name, "candidate_path": str(candidate),
                          "candidate_sha256": digest(candidate),
                          "expected_current_sha256": digest(profile / name)})
        return profile, {"profile_directory": "profiles/iphone313",
                         "rollback_name": "rollback-policy-test", "files": files}

    def test_profile_policy_and_manifest_use_existing_preflight_and_rollback(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            profile, manifest = self.profile_fixture(root)
            order = []
            result = stage(manifest, root / "boot",
                           usb_preflight=lambda: order.append("usb") or
                           {"state": "configured"},
                           media_check=lambda *_: order.append("media"))
            self.assertEqual(order, ["usb", "media"])
            self.assertEqual(Path(result["rollback"]),
                             profile / manifest["rollback_name"])
            for entry in manifest["files"]:
                self.assertEqual(digest(profile / entry["name"]),
                                 entry["candidate_sha256"])
                self.assertEqual(digest(Path(result["rollback"]) / entry["name"]),
                                 entry["expected_current_sha256"])
                self.assertEqual(result["files"][entry["name"]],
                                 {"before": entry["expected_current_sha256"],
                                  "after": entry["candidate_sha256"]})
            self.assertEqual((root / "boot/native/kernel.bin").read_bytes(),
                             b"accepted N45 kernel")

    def test_profile_readback_failure_restores_every_changed_file(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            profile, manifest = self.profile_fixture(root)
            checked_copy = staging.checked_copy

            def corrupt_manifest_copy(source, target, expected):
                checked_copy(source, target, expected)
                if Path(target).name == "manifest.json.applehv-new":
                    Path(target).write_bytes(b"corrupted after copy verification")

            with patch.object(staging, "checked_copy", corrupt_manifest_copy):
                with self.assertRaisesRegex(IOError, "staged boot file hash mismatch"):
                    staging.stage_files(manifest, root / "boot")
            for entry in manifest["files"]:
                self.assertEqual(digest(profile / entry["name"]),
                                 entry["expected_current_sha256"])
                self.assertEqual(digest(profile / manifest["rollback_name"] /
                                        entry["name"]),
                                 entry["expected_current_sha256"])
                self.assertEqual(digest(entry["candidate_path"]),
                                 entry["candidate_sha256"])

    def test_profile_module_requires_hash_and_preserves_exact_rollback(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            profile, manifest = self.profile_fixture(root)
            live = profile / "module.bin"
            live.write_bytes(b"old module")
            candidate = root / "module.candidate"
            candidate.write_bytes(b"new module")
            entry = {"name": "module.bin", "candidate_path": str(candidate),
                     "candidate_sha256": digest(candidate),
                     "expected_current_sha256": digest(live)}
            manifest["files"] = [entry]
            native_manifest = dict(manifest)
            del native_manifest["profile_directory"]
            with self.assertRaisesRegex(ValueError, "unsafe or duplicate boot filename"):
                staging.stage_files(native_manifest, root / "boot")
            with self.assertRaisesRegex(ValueError, "candidate hash mismatch"):
                staging.stage_files(dict(manifest, files=[dict(entry,
                                    candidate_sha256="0" * 64)]), root / "boot")
            self.assertEqual(live.read_bytes(), b"old module")
            self.assertFalse((profile / manifest["rollback_name"]).exists())
            result = staging.stage_files(manifest, root / "boot")
            self.assertEqual(digest(live), entry["candidate_sha256"])
            self.assertEqual(digest(Path(result["rollback"]) / "module.bin"),
                             entry["expected_current_sha256"])
            self.assertEqual(result["files"]["module.bin"],
                             {"before": entry["expected_current_sha256"],
                              "after": entry["candidate_sha256"]})
            self.assertEqual((root / "boot/native/kernel.bin").read_bytes(),
                             b"accepted N45 kernel")

    def test_unsafe_profile_paths_never_copy_files(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            profile, manifest = self.profile_fixture(root)
            for name in ("", ".", "profiles", "/profiles/iphone313", "../outside",
                         "profiles/..", "profiles/../outside", "profiles//iphone313",
                         "profiles/iphone313/", "profiles/iphone313/child",
                         "native/../profiles/iphone313", "profiles\\iphone313",
                         None, 123):
                with self.subTest(name=name), \
                     patch.object(staging, "checked_copy") as copy:
                    with self.assertRaisesRegex(ValueError, "unsafe profile directory"):
                        staging.stage_files(dict(manifest, profile_directory=name),
                                            root / "boot")
                    copy.assert_not_called()
            self.assertFalse((profile / manifest["rollback_name"]).exists())

    def test_profile_symlink_components_are_rejected(self):
        for component in ("profiles", "profiles/iphone313"):
            with self.subTest(component=component), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                _, manifest = self.profile_fixture(root)
                link = root / "boot" / component
                outside = root / "outside"
                link.rename(outside)
                link.symlink_to(outside, target_is_directory=True)
                with patch.object(staging, "checked_copy") as copy:
                    with self.assertRaisesRegex(ValueError, "symlinks"):
                        staging.stage_files(manifest, root / "boot")
                    copy.assert_not_called()

    def test_native_default_does_not_enable_profile_only_filenames(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            _, manifest = self.profile_fixture(root)
            del manifest["profile_directory"]
            for entry in manifest["files"]:
                with self.subTest(name=entry["name"]):
                    with self.assertRaisesRegex(ValueError, "unsafe or duplicate boot filename"):
                        staging.stage_files(dict(manifest, files=[entry]), root / "boot")
            self.assertEqual((root / "boot/native/kernel.bin").read_bytes(),
                             b"accepted N45 kernel")

    def test_archive_only_after_verified_postrun_and_keep_two(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            native = root / "boot/native"
            native.mkdir(parents=True)
            live = native / "kernel.bin"
            live.write_bytes(b"current kernel")
            for name in ("rollback-current", "rollback-known-good",
                         "rollback-old"):
                folder = native / name
                folder.mkdir()
                (folder / "kernel.bin").write_bytes(name.encode())
            image = root / "post/data-postsession.hfs"
            image.parent.mkdir()
            image.write_bytes(b"clean synthetic volume")
            report = {"root_sha256": "a" * 64,
                      "data_sha256": digest(image), "data_clean_bit": True,
                      "data_fsck_exit": 0, "bytes": image.stat().st_size,
                      "metadata": ("a" * 64 + "  /dev/mmcblk2p1\n" +
                                   digest(image) + "  /dev/mmcblk2p2\n")}
            report_path = image.parent / "serial-postrun-image-report.json"
            report_path.write_text(json.dumps(report))
            manifest = {"root_sha256": "a" * 64,
                        "rollback_name": "rollback-current",
                        "files": [{"name": "kernel.bin",
                                   "candidate_sha256": digest(live)}]}
            archive = root / "work/archive"
            result = staging.archive_verified_rollbacks(
                manifest, root / "boot", report_path, archive,
                ["rollback-current", "rollback-known-good"],
                media_check=lambda _: None)
            self.assertEqual(result["archived_count"], 1)
            self.assertFalse((native / "rollback-old").exists())
            self.assertEqual((archive / "rollback-old/kernel.bin").read_bytes(),
                             b"rollback-old")
            self.assertTrue((native / "rollback-current").is_dir())
            self.assertTrue((native / "rollback-known-good").is_dir())
            recorded = json.loads((archive / "archive-manifest.json").read_text())
            self.assertEqual(recorded["archived"][0]["files"][0]["sha256"],
                             digest(archive / "rollback-old/kernel.bin"))

    def test_failed_postrun_never_removes_rollback(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            native = root / "boot/native"
            native.mkdir(parents=True)
            live = native / "kernel.bin"
            live.write_bytes(b"current")
            for name in ("rollback-current", "rollback-known-good",
                         "rollback-old"):
                (native / name).mkdir()
                (native / name / "kernel.bin").write_bytes(b"old")
            image = root / "post/data-postsession.hfs"
            image.parent.mkdir()
            image.write_bytes(b"dirty")
            report_path = image.parent / "serial-postrun-image-report.json"
            report_path.write_text(json.dumps({
                "root_sha256": "a" * 64, "data_sha256": digest(image),
                "data_clean_bit": False, "data_fsck_exit": 0,
                "bytes": image.stat().st_size, "metadata": ""}))
            with self.assertRaisesRegex(ValueError, "integrity checks"):
                staging.archive_verified_rollbacks(
                    {"root_sha256": "a" * 64,
                     "rollback_name": "rollback-current",
                     "files": [{"name": "kernel.bin",
                                "candidate_sha256": digest(live)}]},
                    root / "boot", report_path, root / "work/archive",
                    ["rollback-current", "rollback-known-good"],
                    media_check=lambda _: None)
            self.assertTrue((native / "rollback-old").exists())
            self.assertFalse((root / "work/archive").exists())

    def test_archive_sources_use_fixed_isolated_7e18_bounds(self):
        self.assertEqual(staging.archive_volume_sources({}),
                         ('/dev/mmcblk2p1', '/dev/mmcblk2p2'))
        m = {'archive_volume_layout': '7E18-isolated-1g',
             'profile_directory': 'profiles/iphone313'}
        self.assertEqual(staging.archive_volume_sources(m),
                         ('/dev/mmcblk2@6293504+846240',
                          '/dev/mmcblk2@7141376+1048576'))
        for key, value in (('archive_volume_layout', 'other-region'),
                           ('profile_directory', 'profiles/m68ap'),
                           ('profile_directory', 'native')):
            with self.assertRaisesRegex(ValueError, 'unreviewed archive'):
                staging.archive_volume_sources(dict(m, **{key: value}))

    def test_verified_m68_sibling_archive_keeps_live_and_two_retained(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp); live = root/'boot/profiles/m68ap'
            live.mkdir(parents=True); (live/'kernel.bin').write_bytes(b'live')
            keep = ['m68ap-app-rollback-20261001-014',
                    'm68ap-stock-rollback-20261001-001']
            old = 'm68ap-camera-rollback-20261001-001'
            for name in keep+[old, 'iphone313-usb-trial2']:
                folder = live.parent/name; folder.mkdir()
                (folder/'kernel.bin').write_bytes(name.encode())
            image = root/'post/data-postsession.hfs'; image.parent.mkdir()
            image.write_bytes(b'clean synthetic M68 volume')
            manifest = dict(profile_directory='profiles/m68ap',
                archive_volume_layout='4A102-M68AP-isolated-1g',
                archive_rollback_layout='m68ap-siblings-20261001',
                root_sha256='a'*64, rollback_name=keep[0],
                files=[dict(name='kernel.bin', candidate_sha256=digest(live/'kernel.bin'))])
            report = dict(root_sha256='a'*64,data_sha256=digest(image),
                data_clean_bit=True,data_fsck_exit=0,bytes=image.stat().st_size,
                metadata='a'*64+'  /dev/mmcblk2@4196352+545968\n'+
                         digest(image)+'  /dev/mmcblk2@4743168+1048576\n')
            post = image.parent/'report.json'; post.write_text(json.dumps(report))
            archive = root/'work/archive'
            result = staging.archive_verified_rollbacks(manifest,root/'boot',post,
                archive,keep,media_check=lambda _: None)
            self.assertEqual(result['archived_count'],1)
            self.assertEqual((archive/old/'kernel.bin').read_bytes(),old.encode())
            self.assertFalse((live.parent/old).exists())
            for name in keep+['iphone313-usb-trial2']:
                self.assertTrue((live.parent/name/'kernel.bin').exists())
            self.assertEqual((live/'kernel.bin').read_bytes(),b'live')
            with self.assertRaisesRegex(ValueError,'unreviewed rollback'):
                staging.archive_rollback_location(dict(manifest,
                    profile_directory='profiles/iphone313'),live)

    def test_usb_preflight_then_exact_rollback_and_stage(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            native = root / "boot/native"
            native.mkdir(parents=True)
            (native / "kernel.bin").write_bytes(b"old kernel")
            candidate = root / "kernel-candidate.bin"
            candidate.write_bytes(b"new kernel")
            manifest = {"rollback_name": "rollback-cache-trial",
                        "files": [{"name": "kernel.bin",
                                   "candidate_path": str(candidate),
                                   "candidate_sha256": digest(candidate),
                                   "expected_current_sha256": digest(native / "kernel.bin")}]}
            order = []
            result = stage(manifest, root / "boot",
                           usb_preflight=lambda: order.append("usb") or
                           {"state": "configured"},
                           media_check=lambda *_: order.append("media"))
            self.assertEqual(order, ["usb", "media"])
            self.assertEqual((native / "kernel.bin").read_bytes(), b"new kernel")
            self.assertEqual((native / "rollback-cache-trial/kernel.bin").read_bytes(),
                             b"old kernel")
            self.assertEqual(result["usb"]["state"], "configured")

    def test_wrong_current_hash_never_changes_live_file(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            native = root / "boot/native"
            native.mkdir(parents=True)
            (native / "kernel.bin").write_bytes(b"unexpected")
            candidate = root / "candidate.bin"
            candidate.write_bytes(b"new")
            manifest = {"rollback_name": "rollback-cache-trial",
                        "files": [{"name": "kernel.bin",
                                   "candidate_path": str(candidate),
                                   "candidate_sha256": digest(candidate),
                                   "expected_current_sha256": "0" * 64}]}
            with self.assertRaisesRegex(ValueError, "live boot file"):
                stage(manifest, root / "boot", usb_preflight=lambda: {},
                      media_check=lambda *_: None)
            self.assertEqual((native / "kernel.bin").read_bytes(), b"unexpected")
            self.assertFalse((native / "rollback-cache-trial").exists())

    def test_kernel_callback_mismatch_never_stages_display(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            native = root / "boot/native"
            native.mkdir(parents=True)
            files = []
            for name in ("kernel.bin", "display.bin"):
                (native / name).write_bytes(b"old " + name.encode())
                candidate = root / (name + ".candidate")
                candidate.write_bytes(b"new " + name.encode())
                files.append({"name": name, "candidate_path": str(candidate),
                              "candidate_sha256": digest(candidate),
                              "expected_current_sha256": digest(native / name)})
            manifest = {"rollback_name": "rollback-callback-test",
                        "files": files,
                        "kernel_word_checks": [{"offset": "0x0",
                                                "value": "0x12345678"}]}
            without_checks = dict(manifest)
            del without_checks["kernel_word_checks"]
            with self.assertRaisesRegex(ValueError, "require kernel word checks"):
                stage(without_checks, root / "boot", usb_preflight=lambda: {},
                      media_check=lambda *_: None)
            with self.assertRaisesRegex(ValueError, "kernel callback mismatch"):
                stage(manifest, root / "boot", usb_preflight=lambda: {},
                      media_check=lambda *_: None)
            self.assertEqual((native / "display.bin").read_bytes(),
                             b"old display.bin")
            self.assertFalse((native / "rollback-callback-test").exists())

    def test_media_check_rejects_host_mounted_data_before_uart_hash(self):
        fake = Path("/tmp/synthetic-jumpdrive-emmc")
        manifest = {"root_sha256": "a" * 64, "data_sha256": "b" * 64}
        with patch.object(staging, "HOST_EMMC", fake), \
             patch.object(staging.subprocess, "check_output",
                          return_value=str(fake) + "-part3\n"), \
             patch.object(staging.subprocess, "run",
                          return_value=Mock(stdout="/run/media/test/data\n")), \
             patch.object(staging, "uart_run") as uart:
            with self.assertRaisesRegex(ValueError, "host-mounted"):
                staging.verify_host_media(Path("/tmp/boot"), manifest)
            uart.assert_not_called()

    def test_reserved_os_mount_blocks_staging_and_archival_before_uart(self):
        with tempfile.TemporaryDirectory() as name:
            fake = Path(name) / "synthetic-emmc"
            for number in (4, 5):
                Path(str(fake) + f"-part{number}").touch()
            manifest = {"root_sha256": "a" * 64, "data_sha256": "b" * 64}
            for number in (4, 5):
                for check in (staging.verify_host_media, staging.verify_archive_media):
                    with self.subTest(partition=number, check=check.__name__):
                        def mounted(command, **kwargs):
                            return Mock(stdout="/synthetic/reserved\n" if command[-1].endswith(f"-part{number}") else "")
                        with patch.object(staging, "HOST_EMMC", fake), \
                             patch.object(staging.subprocess, "check_output", return_value=str(fake) + "-part3\n"), \
                             patch.object(staging.subprocess, "run", side_effect=mounted), \
                             patch.object(staging, "uart_run") as uart:
                            with self.assertRaisesRegex(ValueError, f"partition {number} is host-mounted"):
                                if check is staging.verify_host_media:
                                    check(Path(name), manifest)
                                else:
                                    check(Path(name))
                            uart.assert_not_called()

    def test_initializer_vector_is_checked_before_staging(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            native = root / "boot/native"
            native.mkdir(parents=True)
            (native / "initializer.bin").write_bytes(b"old vector")
            candidate = root / "initializer.candidate"
            candidate.write_bytes(b"\x04\x00\x00\x14new vector")
            manifest = {"rollback_name": "rollback-vector-test",
                        "files": [{"name": "initializer.bin",
                                   "candidate_path": str(candidate),
                                   "candidate_sha256": digest(candidate),
                                   "expected_current_sha256": digest(native / "initializer.bin")}]}
            with self.assertRaisesRegex(ValueError, "requires vector word checks"):
                staging.validate(manifest, root / "boot")
            manifest["initializer_word_checks"] = [
                {"offset": "0x0", "value": "0x14000005"}]
            with self.assertRaisesRegex(ValueError, "initializer vector mismatch"):
                staging.validate(manifest, root / "boot")
            manifest["initializer_word_checks"][0]["value"] = "0x14000004"
            stage(manifest, root / "boot", usb_preflight=lambda: {},
                  media_check=lambda *_: None)
            self.assertEqual((native / "initializer.bin").read_bytes(),
                             candidate.read_bytes())
            self.assertEqual((native / "rollback-vector-test/initializer.bin").read_bytes(),
                             b"old vector")


if __name__ == "__main__":
    unittest.main()
