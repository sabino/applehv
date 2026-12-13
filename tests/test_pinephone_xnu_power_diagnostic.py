"""Synthetic sleep/heartbeat bundle checks; no Apple image or phone is used."""

import hashlib
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest

from scripts.build_pinephone_xnu_power_diagnostic import (
    arm_branch, build, thumb_branch)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class PowerDiagnosticTests(unittest.TestCase):
    def setUp(self):
        temporary = TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        kernel = bytearray(0x200)
        kernel[0x100:0x104] = bytes.fromhex("90402de9")
        kernel[0x140:0x144] = bytes.fromhex("90b501af")
        timer = bytearray(0x10000)
        timer[0x4a0:0x4a4] = arm_branch(0xc06d04a0, 0xc005aa7c, True)
        self.kernel = self.root / "kernel.bin"
        self.timer = self.root / "timer.bin"
        self.kernel.write_bytes(kernel)
        self.timer.write_bytes(timer)

    def args(self, name):
        return SimpleNamespace(
            source_kernel=self.kernel, kernel_sha256=digest(self.kernel),
            source_timer=self.timer, timer_sha256=digest(self.timer),
            sleep_entry_va=0xc0000100, sleep_entry_bytes="90402de9",
            idle_timer_entry_va=0xc0000140,
            idle_timer_entry_bytes="90b501af",
            clock_call_va=0xc06d04a0,
            clock_call_bytes=self.timer.read_bytes()[0x4a0:0x4a4].hex(),
            original_clock_handler_va=0xc005aa7c,
            serial_putc_va=0xc0160655,
            console_ready_va=0xc06cd478,
            kernel_virtual_base=0xc0000000,
            timer_virtual_base=0xc06d0000,
            slot_offset=0x8000, max_hook_bytes=0x1000,
            out=self.root / name)

    def test_checked_bundle_changes_only_sites_and_free_slot(self):
        args = self.args("output")
        before = (digest(self.kernel), digest(self.timer))
        report = build(args)
        self.assertTrue(report["passed"], report)
        self.assertFalse(report["device_written"])
        self.assertFalse(report["physical_executed"])
        self.assertLessEqual(report["hook_bytes"], args.max_hook_bytes)
        source_kernel = self.kernel.read_bytes()
        source_timer = self.timer.read_bytes()
        patched_kernel = (args.out / "kernel.bin").read_bytes()
        patched_timer = (args.out / "timer.bin").read_bytes()
        self.assertEqual(patched_kernel[:0x100], source_kernel[:0x100])
        self.assertEqual(patched_kernel[0x104:0x140],
                         source_kernel[0x104:0x140])
        self.assertEqual(patched_kernel[0x140:0x144],
                         thumb_branch(args.idle_timer_entry_va,
                                      int(report["idle_timer_hook_va"], 16)))
        self.assertEqual(patched_kernel[0x144:], source_kernel[0x144:])
        self.assertEqual(patched_timer[:0x4a0], source_timer[:0x4a0])
        self.assertEqual(patched_timer[0x4a4:0x8000],
                         source_timer[0x4a4:0x8000])
        self.assertEqual(patched_timer[0x9000:], source_timer[0x9000:])
        self.assertEqual(patched_timer[0x8000:0x8000 + report["hook_bytes"]],
                         (args.out / "diagnostic.bin").read_bytes())
        self.assertIn(b"AppleHV: deep sleep entry\n", patched_timer)
        self.assertIn(b"AppleHV: alive\n", patched_timer)
        self.assertIn(b"AppleHV: idle sleep request\n", patched_timer)
        self.assertEqual((digest(self.kernel), digest(self.timer)), before)
        with self.assertRaises(FileExistsError):
            build(args)

    def test_rejects_bootstrap_page_table_slot(self):
        args = self.args("page-table")
        args.slot_offset = 0x4000
        report = build(args)
        self.assertFalse(report["passed"])
        self.assertIn("MMU page table", report["error"])
        self.assertFalse((args.out / "timer.bin").exists())

    def test_rejects_wrong_clock_target(self):
        args = self.args("clock-target")
        args.original_clock_handler_va += 4
        report = build(args)
        self.assertFalse(report["passed"])
        self.assertIn("handler address mismatch", report["error"])
        self.assertFalse((args.out / "kernel.bin").exists())

    def test_rejects_input_hash_mismatch(self):
        args = self.args("wrong-hash")
        args.timer_sha256 = "0" * 64
        report = build(args)
        self.assertFalse(report["passed"])
        self.assertIn("hash mismatch", report["error"])
        self.assertFalse((args.out / "timer.bin").exists())

    def test_thumb_branch_encodes_unlinked_branch_and_rejects_bad_targets(self):
        self.assertEqual(thumb_branch(0x1000, 0x1004),
                         bytes.fromhex("00f000b8"))
        with self.assertRaises(ValueError):
            thumb_branch(0x1000, 0x1005)
        with self.assertRaises(ValueError):
            thumb_branch(0x1000, 0x2000000)


if __name__ == "__main__":
    unittest.main()
