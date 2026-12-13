"""Synthetic guarded FEL LCD flow; no USB, camera, or phone access."""

import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import run_pinephone_fel_guarded_lcd_journal as guarded  # noqa: E402
from decode_pinephone_sram_boot_log import CAPACITY, DUMP_SIZE, MAGIC  # noqa: E402


EXPECTED_SHA = "a" * 64


def journal():
    data = bytearray(DUMP_SIZE)
    struct.pack_into("<8I", data, 0, MAGIC, 1, CAPACITY, 1, 0, 4, 0, 32)
    struct.pack_into("<II", data, 32, (1 << 24) | 4, 1)
    return bytes(data)


class FakeClock:
    def __init__(self, usb, *, wrong_identity=False):
        self.value = 0.0
        self.usb = usb
        self.wrong_identity = wrong_identity
        self.after_reset = False

    def monotonic(self):
        return self.value

    def sleep(self, seconds):
        self.value += seconds
        if self.after_reset and self.value >= 1:
            self.usb.joinpath("devnum").write_text("11\n")
            if self.wrong_identity:
                self.usb.joinpath("idProduct").write_text("0000\n")


class FakeFel:
    def __init__(self, clock, *, fail_post_read=False):
        self.clock = clock
        self.fail_post_read = fail_post_read
        self.calls = []
        self.original = bytes((i * 13) & 255 for i in range(DUMP_SIZE))
        self.memory = self.original

    def __call__(self, command, **kwargs):
        args = command[3:]
        self.calls.append(args)
        if args == ["version"]:
            return subprocess.CompletedProcess(command, 0,
                                               "AWUSBFEX soc=00001689(A64) ok\n", "")
        if args[0] == "read":
            target = Path(args[-1])
            if target.name == "sram-log.bin" and self.fail_post_read:
                return subprocess.CompletedProcess(command, 2, "", "USB receive timeout")
            target.write_bytes(self.memory)
            return subprocess.CompletedProcess(command, 0, "", "")
        if args[0] == "write":
            self.memory = Path(args[-1]).read_bytes()
            return subprocess.CompletedProcess(command, 0, "", "")
        if args[0] == "writel" and "reset64" in args:
            self.clock.after_reset = True
            self.memory = journal()
            return subprocess.CompletedProcess(command, 0, "", "")
        raise AssertionError(args)


class GuardedLcdJournalTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.usb_root = self.root / "sys"
        self.usb = self.usb_root / "3-1.2"
        self.usb.mkdir(parents=True)
        for name, value in (("idVendor", "1f3a\n"), ("idProduct", "efe8\n"),
                            ("busnum", "3\n"), ("devnum", "10\n")):
            self.usb.joinpath(name).write_text(value)
        self.upload = self.root / "upload.json"
        self.upload.write_text(json.dumps({
            "passed": True, "upload_verified": True, "watchdog_state": "disabled",
            "device": "003:010", "execution_requested": False,
            "storage_write_requested": False,
            "image": {"raw_sha256": EXPECTED_SHA,
                      "entry_address": "0x40080000",
                      "load_address": "0x40080000"},
        }))

    def run_case(self, address="0x12000", *, wrong_identity=False,
                 fail_post_read=False):
        clock = FakeClock(self.usb, wrong_identity=wrong_identity)
        fel = FakeFel(clock, fail_post_read=fail_post_read)
        report = guarded.run_guarded(
            Path("/fake/sunxi-fel"), self.upload, EXPECTED_SHA,
            "003:010", "3-1.2", address, self.root / "run",
            usb_root=self.usb_root, command_runner=fel,
            monotonic=clock.monotonic, sleep=clock.sleep)
        return report, fel

    def test_verified_recovery_and_selected_address(self):
        for address in ("0x12000", "0x28000"):
            with self.subTest(address=address), tempfile.TemporaryDirectory() as directory:
                # Each run has fresh USB and evidence paths.
                self.root = Path(directory)
                self.usb_root = self.root / "sys"
                self.usb = self.usb_root / "3-1.2"
                self.usb.mkdir(parents=True)
                for name, value in (("idVendor", "1f3a\n"),
                                    ("idProduct", "efe8\n"),
                                    ("busnum", "3\n"), ("devnum", "10\n")):
                    self.usb.joinpath(name).write_text(value)
                self.upload = self.root / "upload.json"
                self.upload.write_text(json.dumps({
                    "passed": True, "upload_verified": True,
                    "watchdog_state": "disabled", "device": "003:010",
                    "execution_requested": False, "storage_write_requested": False,
                    "image": {"raw_sha256": EXPECTED_SHA,
                              "entry_address": "0x40080000",
                              "load_address": "0x40080000"},
                }))
                report, fel = self.run_case(address)
                self.assertTrue(report["passed"])
                self.assertTrue(report["recovered"])
                self.assertTrue(report["sram_restored"])
                self.assertEqual(report["journal_address"], address)
                self.assertEqual(report["new_device"], "003:011")
                self.assertEqual(fel.memory, fel.original)
                self.assertTrue(all(call[1] == address for call in fel.calls
                                    if call[0] in ("read", "write")))
                decoded = json.loads((self.root / "run/decoded.json").read_text())
                self.assertEqual(decoded["sram_address"], address)
                self.assertEqual(decoded["stages"][0]["name"],
                                 "chip_boot_enter")

    def test_hash_and_initial_identity_reject_before_device_calls(self):
        clock = FakeClock(self.usb)
        fel = FakeFel(clock)
        with self.assertRaisesRegex(ValueError, "reviewed Image"):
            guarded.run_guarded(Path("/fake/fel"), self.upload, "b" * 64,
                                "003:010", "3-1.2", "0x12000", self.root / "bad",
                                usb_root=self.usb_root, command_runner=fel)
        self.usb.joinpath("idVendor").write_text("ffff\n")
        with self.assertRaisesRegex(ValueError, "A64 FEL"):
            guarded.run_guarded(Path("/fake/fel"), self.upload, EXPECTED_SHA,
                                "003:010", "3-1.2", "0x12000", self.root / "bad2",
                                usb_root=self.usb_root, command_runner=fel)
        self.assertEqual(fel.calls, [])
        self.assertFalse((self.root / "bad").exists())
        self.assertFalse((self.root / "bad2").exists())

    def test_changed_usb_identity_blocks_journal_read_and_restore(self):
        report, fel = self.run_case(wrong_identity=True)
        self.assertFalse(report["passed"])
        self.assertFalse(report["recovered"])
        self.assertFalse(report["sram_restored"])
        self.assertIn("A64 FEL", report["error"])
        self.assertFalse(any("sram-log.bin" in str(call) for call in fel.calls))
        self.assertFalse(any("sram-original.bin" in str(call)
                             for call in fel.calls if call[0] == "write"))

    def test_optional_camera_regular_file_rejected_before_fel(self):
        camera = self.root / "not-a-camera"
        camera.write_bytes(b"")
        clock = FakeClock(self.usb)
        fel = FakeFel(clock)
        with self.assertRaisesRegex(ValueError, "character device"):
            guarded.run_guarded(
                Path("/fake/sunxi-fel"), self.upload, EXPECTED_SHA,
                "003:010", "3-1.2", "0x12000", self.root / "bad-camera",
                usb_root=self.usb_root, command_runner=fel, camera=camera)
        self.assertEqual(fel.calls, [])
        self.assertFalse((self.root / "bad-camera").exists())

    def test_post_reset_transport_failure_has_no_blind_restore(self):
        report, fel = self.run_case(fail_post_read=True)
        self.assertFalse(report["passed"])
        self.assertTrue(report["recovered"])
        self.assertFalse(report["sram_restored"])
        self.assertEqual(report["device_state"], "unknown")
        self.assertEqual(fel.calls[-1][0], "read")
        self.assertFalse(any("sram-original.bin" in str(call)
                             for call in fel.calls if call[0] == "write"))

    def test_plan_cli_has_no_usb_dependency(self):
        command = [sys.executable, str(ROOT / "scripts/run_pinephone_fel_guarded_lcd_journal.py"),
                   "--upload", str(self.upload), "--image-sha256", EXPECTED_SHA,
                   "--device", "003:010", "--port", "3-1.2",
                   "--journal-address", "0x12000"]
        result = subprocess.run(command, cwd=ROOT, capture_output=True,
                                text=True, check=True)
        self.assertTrue(json.loads(result.stdout)["plan_only"])
        self.assertFalse((self.root / "run").exists())


if __name__ == "__main__":
    unittest.main()
