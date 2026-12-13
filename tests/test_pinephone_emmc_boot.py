"""Synthetic FAT-directory fixtures for SD-independent staging and rollback."""

from contextlib import contextmanager
import gzip
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch
import zlib

from scripts import build_pinephone_emmc_boot as builder
from scripts import stage_pinephone_visible_selector as stager
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_pinephone_visible_selector import PROFILES, RECORDS, TRIAL_RECORD
from scripts.build_pinephone_visible_selector import validated_profile_paths, router_command


def sha(data):
    return hashlib.sha256(data).hexdigest()


@contextmanager
def fixture(root):
    source, recovery, fat, sd = [root / name for name in
                                 ("selector", "recovery", "AHVBOOT", "SD")]
    for path in (source, recovery, fat, sd):
        path.mkdir()
    original = legacy_script("echo synthetic Jumpdrive\n")
    (recovery / "boot.scr").write_bytes(original)
    fit = b"synthetic-selector-FIT"
    (source / "applehv-selector.itb").write_bytes(fit)
    (source / "report.json").write_text(json.dumps({
        "fit_bytes": len(fit), "fit_sha256": sha(fit),
        "jumpdrive_sha256": sha(original),
        "storage_written": False, "physical_executed": False,
    }))
    images = {
        "Image.gz": gzip.compress(b"synthetic arm64 kernel", mtime=0),
        "initramfs.gz": gzip.compress(b"synthetic cpio", mtime=0),
        "sun50i-a64-pinephone-1.2.dtb": b"synthetic board DTB",
    }
    expected = {}
    for name, data in images.items():
        (recovery / name).write_bytes(data)
        expected[name] = {"bytes": len(data), "sha256": sha(data),
                          "address": builder.JUMPDRIVE_PAYLOADS[name]["address"]}
        if name.endswith(".gz"):
            expected[name]["uncompressed_bytes"] = len(gzip.decompress(data))
    profiles = {}
    for code, (_, relative) in PROFILES.items():
        path = fat / relative.lstrip("/")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(legacy_script("echo profile " + code + "\n"))
        profiles[code] = path
    old_router = legacy_script("echo old AHVBOOT router\n")
    (fat / "boot.scr").write_bytes(old_router)
    (sd / "boot.scr").write_bytes(b"known-good independent SD override")
    (sd / "AHVONCE.BIN").write_bytes(b"D")
    (fat / "selector").mkdir()
    (fat / "selector/applehv-selector.itb").write_bytes(b"previous FIT")
    (fat / "selector/report.json").write_bytes(b"previous report")
    with patch.object(builder, "JUMPDRIVE_SHA256", sha(original)), \
         patch.object(builder, "JUMPDRIVE_PAYLOADS", expected), \
         patch.object(stager, "JUMPDRIVE_SHA256", sha(original)), \
         patch.object(stager, "JUMPDRIVE_PAYLOADS", expected):
        bundle = root / "bundle"
        builder.build(source, recovery, profiles, fat / "boot.scr", bundle)
        yield fat, sd, bundle, images, old_router, source, recovery, profiles


class PinePhoneEmmcBootTests(unittest.TestCase):
    def test_isolated_production_route_keeps_older_profile_and_sd_files(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, sd, _, _, _, source, recovery, profiles = f
            previous = {code: p.read_bytes() for code, p in profiles.items()}
            sd_before = (sd / "boot.scr").read_bytes()
            selected = fat / "profiles/iphone313-production1/native.guarded.scr"
            selected.parent.mkdir()
            selected.write_bytes(legacy_script("echo synthetic production 7E18\n"))
            paths = validated_profile_paths()
            paths["3"] = "/profiles/iphone313-production1/native.guarded.scr"
            bundle = Path(name) / "production-bundle"
            builder.build(source, recovery, {**profiles, "3": selected},
                          fat / "boot.scr", bundle, profile_paths=paths)
            stager.stage_files(bundle, fat, None, Path(name) / "rollback-production")
            command = command_from_legacy((fat / "boot.scr").read_bytes())
            self.assertIn(paths["3"], command)
            self.assertEqual({code: p.read_bytes() for code, p in profiles.items()}, previous)
            self.assertEqual((sd / "boot.scr").read_bytes(), sd_before)
            selected.write_bytes(b"unexpected later change")
            with self.assertRaisesRegex(ValueError, "live profile differs"):
                stager.validate_live(fat, None, json.loads((bundle / "report.json").read_text()))

    def test_unsafe_duplicate_and_sd_profile_routes_are_refused(self):
        for bad in ("/profiles/../raw/native.guarded.scr", "/profiles/.hidden/native.guarded.scr",
                    "/native/kernel.bin", "/native/native.guarded.scr", "/profiles/a/other.scr"):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "unsafe profile"):
                validated_profile_paths({**validated_profile_paths(), "3": bad})
        paths = validated_profile_paths()
        with self.assertRaisesRegex(ValueError, "distinct"):
            validated_profile_paths({**paths, "M": paths["3"]})
        with self.assertRaisesRegex(ValueError, "all profile paths"):
            validated_profile_paths({"3": paths["3"]})
        with self.assertRaisesRegex(ValueError, "eMMC router"):
            router_command("echo recovery\n", 16, {code: 32 for code in PROFILES},
                           profile_paths={**paths, "3": "/profiles/new/native.guarded.scr"})

    def test_router_recovers_from_rtc_without_sd_or_disk_marker(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            _, _, bundle, images, _, _, _, _ = f
            command = command_from_legacy((bundle / "boot.selector.scr").read_bytes())
            for text in ("AHVONCE", "fatwrite", "mmc 0:", "setenv devnum 0"):
                self.assertNotIn(text, command)
            for code in "3MNRF":
                self.assertIn(f'itest.l *0x1f00100 == 0x{RECORDS[code]:08x}', command)
            for name, data in images.items():
                self.assertIn("/jumpdrive/" + name, command)
                stored = int.from_bytes(zlib.crc32(data).to_bytes(4, "big"), "little")
                self.assertIn(f'itest.l *0x4f7fff00 == {stored:#x}', command)
            self.assertIn("booti 0x40080000 0x4fe00000:", command)
            self.assertEqual((bundle / "applehv-selector.itb").read_bytes(),
                             b"synthetic-selector-FIT")

    def test_stages_emmc_only_and_preserves_exact_host_rollback(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, sd, bundle, images, old_router, _, _, _ = f
            before_sd = {p.name: p.read_bytes() for p in sd.iterdir()}
            backup = Path(name) / "backup"
            result = stager.stage_files(bundle, fat, None, backup)
            self.assertTrue(result["passed"])
            self.assertTrue(all(p.startswith("AHVBOOT:") for p in result["writes"]))
            self.assertEqual(result["writes"][-1], "AHVBOOT:/boot.scr")
            self.assertEqual((backup / "boot.scr").read_bytes(), old_router)
            self.assertEqual((backup / "applehv-selector.itb").read_bytes(), b"previous FIT")
            for filename, data in images.items():
                self.assertEqual((fat / "jumpdrive" / filename).read_bytes(), data)
            self.assertEqual({p.name: p.read_bytes() for p in sd.iterdir()}, before_sd)

    def test_dry_run_creates_no_live_files_or_backup(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, _, bundle, _, _, _, _, _ = f
            before = {str(p.relative_to(fat)): p.read_bytes()
                      for p in fat.rglob("*") if p.is_file()}
            backup = Path(name) / "backup"
            result = stager.stage_files(bundle, fat, None, backup, dry_run=True)
            self.assertTrue(result["passed"])
            self.assertEqual(result["writes"], [])
            self.assertFalse(backup.exists())
            self.assertEqual({str(p.relative_to(fat)): p.read_bytes()
                              for p in fat.rglob("*") if p.is_file()}, before)

    def test_changed_router_or_recovery_payload_refuses_before_write(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, _, bundle, _, old_router, _, _, _ = f
            backup = Path(name) / "backup"
            (fat / "boot.scr").write_bytes(b"unexpected live router")
            with self.assertRaisesRegex(ValueError, "router preimage differs"):
                stager.stage_files(bundle, fat, None, backup)
            (fat / "boot.scr").write_bytes(old_router)
            (bundle / "jumpdrive/Image.gz").write_bytes(b"corrupt")
            with self.assertRaisesRegex(ValueError, "bundle hash mismatch"):
                stager.stage_files(bundle, fat, None, backup)
            self.assertFalse(backup.exists())
            self.assertEqual((fat / "boot.scr").read_bytes(), old_router)

    def test_failed_publication_restores_prior_tree_and_keeps_sd(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, sd, bundle, _, _, _, _, _ = f
            before = {str(p.relative_to(fat)): p.read_bytes()
                      for p in fat.rglob("*") if p.is_file()}
            sd_before = (sd / "boot.scr").read_bytes()
            replace = stager.os.replace
            failed = False

            def fail_report(source, target):
                nonlocal failed
                if Path(target) == fat / "selector/report.json" and not failed:
                    failed = True
                    raise OSError("synthetic publication failure")
                return replace(source, target)

            with patch.object(stager.os, "replace", side_effect=fail_report):
                with self.assertRaisesRegex(OSError, "publication failure"):
                    stager.stage_files(bundle, fat, None, Path(name) / "backup")
            self.assertEqual({str(p.relative_to(fat)): p.read_bytes()
                              for p in fat.rglob("*") if p.is_file()}, before)
            self.assertEqual((sd / "boot.scr").read_bytes(), sd_before)

    def test_corrupt_source_refuses_without_output_directory(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, _, _, _, _, source, recovery, profiles = f
            (recovery / "Image.gz").write_bytes(b"bad kernel")
            output = Path(name) / "rejected"
            with self.assertRaisesRegex(ValueError, "input hash/size differs"):
                builder.build(source, recovery, profiles, fat / "boot.scr", output)
            self.assertFalse(output.exists())

    def test_automation_trial_is_consumed_and_failure_armed_before_source(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, _, _, _, _, source, recovery, profiles = f
            trial = fat / "profiles/synthetic-volatile-trial"
            trial.mkdir()
            script = legacy_script("echo synthetic early-watchdog trial\n")
            (trial / "native.guarded.scr").write_bytes(script)
            (trial / "initializer.bin").write_bytes(b"synthetic initializer")
            manifest = {
                "explicit_trial": True, "physical_writes_enabled": False,
                "files": [{"name": p.name, "bytes": p.stat().st_size,
                           "sha256": sha(p.read_bytes())} for p in trial.iterdir()],
            }
            (trial / "manifest.json").write_text(json.dumps(manifest))
            bundle = Path(name) / "with-trial"
            builder.build(source, recovery, profiles, fat / "boot.scr", bundle, trial)
            command = command_from_legacy((bundle / "boot.selector.scr").read_bytes())
            self.assertIn(f'itest.l *0x1f00100 == 0x{TRIAL_RECORD:08x}', command)
            route = command.index('if test "${ahv_route}" = "T";')
            run = command.index('source 0x4f800000', route)
            consume = command.rindex('mw.l 0x1f00100 0\n', 0, route)
            arm = command.rindex(f'mw.l 0x1f00100 0x{RECORDS["F"]:08x}', route, run)
            self.assertLess(consume, arm)
            self.assertLess(arm, run)
            stager.stage_files(bundle, fat, None, Path(name) / "dry", dry_run=True)
            (trial / "initializer.bin").write_bytes(b"changed dependency")
            with self.assertRaisesRegex(ValueError, "trial dependency differs"):
                stager.stage_files(bundle, fat, None, Path(name) / "refused")
            self.assertFalse((Path(name) / "refused").exists())

    def test_emmc_media_guard_needs_no_sd_device(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            emmc = root / "synthetic-emmc"
            for number in range(1, 6):
                Path(str(emmc) + f"-part{number}").touch()
            with patch.object(stager, "HOST_EMMC", emmc), \
                 patch.object(stager, "mounted_source", return_value=Path(str(emmc) + "-part3")), \
                 patch.object(stager.subprocess, "run", return_value=Mock(stdout="")) as check:
                stager.verify_media(root, router_media="emmc")
                self.assertEqual(check.call_count, 4)

    def test_explicit_restore_returns_previous_files_without_touching_sd(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, sd, bundle, _, _, _, _, _ = f
            before = {str(p.relative_to(fat)): p.read_bytes()
                      for p in fat.rglob("*") if p.is_file()}
            sd_before = {p.name: p.read_bytes() for p in sd.iterdir()}
            backup = Path(name) / "backup"
            stager.stage_files(bundle, fat, None, backup)
            barriers = []
            def sync_barrier():
                barriers.append((fat / "boot.scr").read_bytes())
                if len(barriers) == 1:
                    self.assertTrue((fat / "jumpdrive/Image.gz").is_file())
            with patch.object(stager.os, "sync", side_effect=sync_barrier):
                result = stager.restore_files(fat, None, backup)
            self.assertTrue(result["passed"])
            self.assertEqual(barriers[0], before["boot.scr"])
            self.assertEqual(len(barriers), 2)
            self.assertEqual(result["restored"][0], "boot.scr")
            self.assertEqual({str(p.relative_to(fat)): p.read_bytes()
                              for p in fat.rglob("*") if p.is_file()}, before)
            self.assertEqual({p.name: p.read_bytes() for p in sd.iterdir()}, sd_before)
            self.assertTrue((backup / "boot.scr").is_file())

    def test_restore_dry_run_and_stale_file_refusal_do_not_write(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, _, bundle, _, _, _, _, _ = f
            backup = Path(name) / "backup"
            stager.stage_files(bundle, fat, None, backup)
            before = {str(p.relative_to(fat)): p.read_bytes()
                      for p in fat.rglob("*") if p.is_file()}
            self.assertTrue(stager.restore_files(fat, None, backup, dry_run=True)["passed"])
            self.assertEqual({str(p.relative_to(fat)): p.read_bytes()
                              for p in fat.rglob("*") if p.is_file()}, before)
            (fat / "jumpdrive/Image.gz").write_bytes(b"unexpected later change")
            with self.assertRaisesRegex(ValueError, "live file differs"):
                stager.restore_files(fat, None, backup)
            self.assertEqual((fat / "boot.scr").read_bytes(), before["boot.scr"])

    def test_corrupt_backup_or_unmanaged_journal_is_refused_before_restore(self):
        with tempfile.TemporaryDirectory() as name, fixture(Path(name)) as f:
            fat, _, bundle, _, _, _, _, _ = f
            backup = Path(name) / "backup"
            stager.stage_files(bundle, fat, None, backup)
            current_router = (fat / "boot.scr").read_bytes()
            original_backup = (backup / "boot.scr").read_bytes()
            (backup / "boot.scr").write_bytes(b"corrupt backup")
            with self.assertRaisesRegex(ValueError, "backup differs"):
                stager.restore_files(fat, None, backup)
            (backup / "boot.scr").write_bytes(original_backup)
            journal = backup / "rollback.json"
            report = json.loads(journal.read_text())
            report["before"]["../native/kernel.bin"] = None
            report["after"]["../native/kernel.bin"] = "0" * 64
            journal.write_text(json.dumps(report))
            with self.assertRaisesRegex(ValueError, "filename set differs"):
                stager.restore_files(fat, None, backup)
            self.assertEqual((fat / "boot.scr").read_bytes(), current_router)


if __name__ == "__main__":
    unittest.main()
