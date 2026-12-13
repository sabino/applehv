"""Synthetic SWP-bundle assembly checks; no Apple firmware or device is used."""

import hashlib
from pathlib import Path
from types import SimpleNamespace
import tempfile
import unittest

from scripts.build_pinephone_xnu_swp_bundle import build


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class SwpBundleTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        kernel = bytearray(0x2000)
        kernel[0x100:0x104] = bytes.fromhex("000000eb")
        self.kernel = self.file("source-kernel.bin", kernel)
        self.timer = self.file("source-timer.bin", bytes(0x2000))
        self.entry = self.file("entry.S", b"""
.section .text.start, "ax"
.global ahv_undef_entry
ahv_undef_entry:
    bx lr
""")
        self.binding = self.file("binding.c", b"void ahv_binding(void) {}\n")
        self.linker = self.file("hook.ld", b"""
SECTIONS {
  . = 0x10100100;
  .text : { KEEP(*(.text.start)) *(.text*) *(.rodata*) }
  .data : { *(.data*) }
  .bss : { *(.bss*) }
  . = ALIGN(4);
  hook_end = .;
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
}
ASSERT(hook_end <= 0x10100900, "synthetic slot overflow")
""")

    def file(self, name, data):
        path = self.root / name
        path.write_bytes(data)
        return path

    def args(self, name):
        return SimpleNamespace(
            source_kernel=self.kernel, kernel_sha256=digest(self.kernel),
            source_timer=self.timer, timer_sha256=digest(self.timer),
            entry=self.entry, binding=self.binding, linker_script=self.linker,
            expected_call_bytes="000000eb", kernel_virtual_base=0x10000000,
            timer_virtual_base=0x10100000, timer_hole_offset=0x100,
            max_hook_bytes=0x800, call_site_va=0x10000100,
            out=self.root / name)

    def test_checked_inputs_placement_and_immutable_work_copies(self):
        args = self.args("bundle")
        inputs = (self.kernel, self.timer, self.entry, self.binding,
                  self.linker)
        before = {path: digest(path) for path in inputs}
        report = build(args)
        self.assertTrue(report["passed"], report)
        self.assertFalse(report["physical_executed"])
        self.assertFalse(report["device_written"])
        self.assertEqual(report["call_site_file_offset"], "0x100")
        self.assertLessEqual(report["hook_bytes"], 0x800)
        modified_kernel = (args.out / "kernel.bin").read_bytes()
        source_kernel = self.kernel.read_bytes()
        self.assertEqual(modified_kernel[:0x100], source_kernel[:0x100])
        self.assertNotEqual(modified_kernel[0x100:0x104],
                            source_kernel[0x100:0x104])
        self.assertEqual(modified_kernel[0x104:], source_kernel[0x104:])
        modified_timer = (args.out / "timer.bin").read_bytes()
        source_timer = self.timer.read_bytes()
        self.assertEqual(modified_timer[:0x100], source_timer[:0x100])
        self.assertEqual(modified_timer[0x900:], source_timer[0x900:])
        self.assertEqual(modified_timer[0x100:0x100 + report["hook_bytes"]],
                         (args.out / "hook.bin").read_bytes())
        self.assertEqual(before, {path: digest(path) for path in inputs})
        with self.assertRaises(FileExistsError):
            build(args)

    def test_wrong_kernel_hash_fails_without_mutating_inputs(self):
        args = self.args("wrong-hash")
        args.kernel_sha256 = "0" * 64
        before = digest(self.kernel)
        report = build(args)
        self.assertFalse(report["passed"])
        self.assertEqual(before, digest(self.kernel))
        self.assertFalse((args.out / "kernel.bin").exists())
        self.assertFalse((args.out / "timer.bin").exists())

    def test_wrong_call_site_fails_without_output_images(self):
        args = self.args("wrong-call")
        args.expected_call_bytes = "010000eb"
        report = build(args)
        self.assertFalse(report["passed"])
        self.assertFalse((args.out / "kernel.bin").exists())
        self.assertFalse((args.out / "timer.bin").exists())


if __name__ == "__main__":
    unittest.main()
