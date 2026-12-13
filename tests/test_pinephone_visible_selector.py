"""Synthetic visible-selector router tests; no hardware or storage access."""

import unittest

from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_pinephone_visible_selector import (
    FIT_ADDRESS,
    FIT_PATH,
    PROFILES,
    RECORD_ADDRESS,
    RECORDS,
    fit_source,
    record,
    router_command,
)


class PinePhoneVisibleSelectorTests(unittest.TestCase):
    def test_record_has_magic_code_complement_and_tail(self):
        for code, value in RECORDS.items():
            self.assertEqual(value & 0xff, 0xa5)
            self.assertEqual((value >> 8) & 0xff, ord(code))
            self.assertEqual((value >> 16) & 0xff, ~ord(code) & 0xff)
            self.assertEqual(value >> 24, 0x5a)
        with self.assertRaises(ValueError):
            record("")
        with self.assertRaises(ValueError):
            record("wide")

    def test_fit_hashes_both_exact_payloads(self):
        source = fit_source()
        self.assertEqual(source.count('algo = "sha256"'), 2)
        self.assertIn('data = /incbin/("Image.gz")', source)
        self.assertIn('compression = "gzip"', source)
        self.assertIn('load = <0x40080000>', source)
        self.assertIn('data = /incbin/("board.dtb")', source)
        self.assertIn('load = <0x4fa00000>', source)
        self.assertIn('default = "selector"', source)

    def test_router_consumes_choice_before_sourcing_profile(self):
        sizes = {"3": 0xcdc, "M": 0xa06, "N": 0x9a6}
        command = router_command("echo Jumpdrive original\n", 0x600123,
                                 sizes)
        for code in "3MN":
            detect = (f"itest.l *0x{RECORD_ADDRESS:x} == "
                      f"0x{RECORDS[code]:08x}")
            self.assertIn(detect, command)
            route = command.index(f'if test "${{ahv_route}}" = "{code}";')
            source = command.index("source 0x4f800000", route)
            consume = command.rindex(f"mw.l 0x{RECORD_ADDRESS:x} 0", 0,
                                     route)
            recovery = command.rindex(
                f"mw.l 0x{RECORD_ADDRESS:x} 0x{RECORDS['F']:08x}",
                route, source)
            self.assertLess(consume, source)
            self.assertLess(recovery, source)
            self.assertIn(PROFILES[code][1], command)
            self.assertIn(f'test "${{filesize}}" = "{sizes[code]:x}"',
                          command)
        self.assertEqual(command_from_legacy(legacy_script(command)), command)

    def test_router_sets_failure_before_hash_checked_fit(self):
        command = router_command("echo Jumpdrive original\n", 0x600123,
                                 {"3": 1, "M": 2, "N": 3})
        pending = command.index(
            f"mw.l 0x{RECORD_ADDRESS:x} 0x{RECORDS['F']:08x}")
        load = command.index(
            f"fatload mmc 1:3 0x{FIT_ADDRESS:x} {FIT_PATH}")
        size = command.index('test "${filesize}" = "600123"')
        boot = command.index(f"bootm 0x{FIT_ADDRESS:x}#selector")
        fallback = command.index("echo Jumpdrive original")
        self.assertLess(pending, load)
        self.assertLess(load, size)
        self.assertLess(size, boot)
        self.assertLess(boot, fallback)
        self.assertIn("previous selector failed - recovery", command)
        self.assertNotIn("echo AppleHV selector: FIT loaded;", command)
        self.assertIn("mw.l 0x01c20cb8 0", command)

    def test_router_rejects_incomplete_or_unbounded_inputs(self):
        with self.assertRaises(ValueError):
            router_command("echo recovery\n", 0, {"3": 1, "M": 2, "N": 3})
        with self.assertRaises(ValueError):
            router_command("echo recovery\n", 1, {"3": 1, "M": 2})
        with self.assertRaises(ValueError):
            router_command("echo recovery\n", 1,
                           {"3": 1, "M": 2, "N": 0x10000})


if __name__ == "__main__":
    unittest.main()
