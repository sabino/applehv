"""Synthetic recovery-selector checks, with no device or firmware access."""

from pathlib import Path
import tempfile
import unittest

from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_jumpdrive_native_selector import (
    JUMPDRIVE_SHA256, build, command_from_legacy, guarded_command,
    selector_command,
)


class JumpdriveNativeSelectorTests(unittest.TestCase):
    def test_script_decode_checks_header_and_payload(self):
        blob = legacy_script("echo recovery\n")
        self.assertEqual(command_from_legacy(blob), "echo recovery\n")
        corrupt = bytearray(blob)
        corrupt[-1] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            command_from_legacy(corrupt)
        corrupt = bytearray(blob)
        corrupt[64:68] = b"\x00\x00\x00\x01"
        with self.assertRaises(ValueError):
            command_from_legacy(corrupt)

    def test_selector_defaults_to_recovery_and_consumes_trigger_first(self):
        command = selector_command("echo Jumpdrive original\n", 0x345)
        self.assertIn("setenv ahv_mode recovery", command)
        self.assertIn("fatload mmc 0:1 0x4f900000 /AHVONCE.BIN 1", command)
        self.assertIn("itest.b *0x4f900000 == 0x54", command)
        self.assertIn("itest.b *0x4f900000 == 0x4e", command)
        consume = command.index("fatwrite mmc 0:1")
        verify = command.index("itest.b *0x4f900000 == 0x44")
        native = command.index("fatload mmc 1:3")
        handoff = command.index("source 0x4f800000")
        fallback = command.index("echo Jumpdrive original")
        self.assertLess(consume, verify)
        self.assertLess(verify, native)
        self.assertLess(native, handoff)
        self.assertLess(handoff, fallback)
        self.assertIn('test "${filesize}" = "345"', command)
        self.assertIn("mw.l 0x01c20cb8 0x0", command)
        self.assertEqual(command_from_legacy(legacy_script(command)), command)

    def test_optional_m68_path_consumes_trigger_without_changing_n45_default(self):
        original = selector_command("echo recovery\n", 0x345)
        self.assertEqual(original, selector_command("echo recovery\n", 0x345, None))
        self.assertNotIn("m68ap", original)
        command = selector_command("echo recovery\n", 0x345, 0x567)
        self.assertIn("setenv ahv_mode recovery", command)
        self.assertIn("0x4d; then setenv ahv_mode m68ap", command)
        self.assertIn("setenv ahv_script /native/native.guarded.scr", command)
        self.assertIn("setenv ahv_script /profiles/m68ap/native.guarded.scr", command)
        self.assertIn("setenv ahv_script_size 345", command)
        self.assertIn("setenv ahv_script_size 567", command)
        self.assertLess(command.index("itest.b *0x4f900000 == 0x44"),
                        command.index("setenv ahv_script /profiles/m68ap"))
        self.assertLess(command.index("source 0x4f800000"), command.index("echo recovery"))
        self.assertEqual(command_from_legacy(legacy_script(command)), command)
        for size in (0, -1, 0x10000):
            with self.assertRaises(ValueError):
                selector_command("echo recovery\n", 0x345, size)

    def test_guarded_script_arms_watchdog_at_handoff(self):
        command = guarded_command("echo Native\nbooti 0x40080000 - 0x4fa00000\n")
        self.assertLess(command.index("mw.l 0x01c20cb4 0x1"),
                        command.index("mw.l 0x01c20cb8 0xb1"))
        self.assertLess(command.index("mw.l 0x01c20cb0 0x14af"),
                        command.index("booti 0x40080000"))
        with self.assertRaises(ValueError):
            guarded_command("echo no boot\n")

    def test_build_rejects_unreviewed_jumpdrive_script(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            recovery = root / "boot.scr"
            recovery.write_bytes(legacy_script("echo recovery\n"))
            native = root / "native.cmd"
            native.write_text("booti 0x40080000 - 0x4fa00000\n")
            with self.assertRaisesRegex(ValueError, "reviewed original"):
                build(recovery, native, root / "out")
            self.assertFalse((root / "out").exists())

    def test_reviewed_hash_is_fixed(self):
        self.assertEqual(len(JUMPDRIVE_SHA256), 64)


if __name__ == "__main__":
    unittest.main()
