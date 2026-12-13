"""Synthetic FEL LCD upload control flow; never contacts hardware."""

import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import run_pinephone_fel_lcd_upload as lcd  # noqa: E402


class FakeFel:
    def __init__(self, *, corrupt_chunk=None, exit2_chunk=None, timeout_chunk=None,
                 dram_mib=3072):
        self.calls = []
        self.corrupt_chunk = corrupt_chunk
        self.exit2_chunk = exit2_chunk
        self.timeout_chunk = timeout_chunk
        self.dram_mib = dram_mib
        self.chunk_number = 0
        self.report_path = None
        self.progress_seen = []

    def __call__(self, command, **kwargs):
        if self.report_path is not None:
            checkpoint = json.loads(self.report_path.read_text())
            assert checkpoint["commands"][-1]["outcome"] == "running"
            assert all(record["outcome"] == "returned"
                       for record in checkpoint["commands"][:-1])
            self.progress_seen.append(checkpoint["chunks_verified"])
        self.calls.append((command[3:], kwargs["timeout"]))
        args = command[3:]
        if args == ["version"]:
            return subprocess.CompletedProcess(command, 0,
                                               "AWUSBFEX soc=00001689(A64) ok\n", "")
        if args[0] == "spl":
            return subprocess.CompletedProcess(command, 0, "", "")
        if args[:3] == ["read", "0x10000", "96"]:
            header = bytearray(96)
            header[4:12] = b"eGON.FEL"
            header[20:24] = b"SPL\x03"
            struct.pack_into("<I", header, 36, self.dram_mib)
            Path(args[3]).write_bytes(header)
            return subprocess.CompletedProcess(command, 0, "", "")
        if args[:3] == ["writel", lcd.WDT_CFG, "1"]:
            return subprocess.CompletedProcess(command, 0, "0x000000b1\n", "")
        if args[:3] == ["writel", lcd.WDT_MODE, "0"]:
            return subprocess.CompletedProcess(command, 0, "0x00000000\n", "")
        if args[:3] == ["writel", lcd.WDT_CTRL, lcd.WDT_RELOAD]:
            index = self.chunk_number
            self.chunk_number += 1
            if index == self.timeout_chunk:
                raise subprocess.TimeoutExpired(command, kwargs["timeout"])
            if index == self.exit2_chunk:
                return subprocess.CompletedProcess(command, 2, "", "usb_bulk_recv timeout")
            position = args.index("write")
            expected = Path(args[position + 2]).read_bytes()
            self.__dict__.setdefault("chunk_lengths", []).append(len(expected))
            read_position = args.index("read")
            observed = Path(args[read_position + 3])
            if index == self.corrupt_chunk:
                expected = b"X" + expected[1:]
            observed.write_bytes(expected)
            return subprocess.CompletedProcess(command, 0, "", "")
        raise AssertionError(f"Unexpected FEL call: {args}")


class FelLcdUploadTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.image = bytearray(lcd.CHUNK_SIZE * 2 + 7)
        self.image[56:60] = b"ARMd"
        struct.pack_into("<QQQ", self.image, 8, lcd.TEXT_OFFSET,
                         len(self.image) + 4096, lcd.FLAGS)
        for offset in range(64, len(self.image)):
            self.image[offset] = offset % 251
        self.image = bytes(self.image)
        self.digest = hashlib.sha256(self.image).hexdigest()
        spl = bytearray(128)
        spl[4:12] = b"eGON.BT0"
        spl[20:24] = b"SPL\x02"
        struct.pack_into("<II", spl, 12, 0x5F0A6C39, len(spl))
        struct.pack_into("<I", spl, 12,
                         sum(struct.unpack("<32I", spl)) & 0xFFFFFFFF)
        self.spl = bytes(spl)
        self.spl_digest = hashlib.sha256(self.spl).hexdigest()

    def run_case(self, fake):
        fake.report_path = self.root / "run/report.json"
        return lcd.upload(Path("/fake/sunxi-fel"), "003:010", self.image,
                          self.digest, self.spl, self.spl_digest,
                          self.root / "run", fake)

    def test_chunk_boundaries_and_verified_success(self):
        fake = FakeFel()
        report = self.run_case(fake)
        self.assertTrue(report["passed"])
        self.assertTrue(report["upload_verified"])
        self.assertEqual(report["chunks_verified"], 3)
        self.assertEqual(fake.chunk_lengths,
                         [lcd.CHUNK_SIZE, lcd.CHUNK_SIZE, 7])
        self.assertEqual(report["readback_sha256"], self.digest)
        self.assertEqual(report["watchdog_state"], "disabled")
        self.assertEqual(fake.calls[-1][0], ["version"])
        self.assertFalse(report["execution_requested"])
        self.assertFalse(report["storage_write_requested"])
        self.assertEqual([call[1] for call in fake.calls if "write" in call[0]],
                         [lcd.ARMED_DEADLINE] * 3)
        self.assertEqual((self.root / "run/readback-0002.bin").stat().st_size, 7)
        self.assertIn(1, fake.progress_seen)
        self.assertIn(2, fake.progress_seen)

    def test_corruption_stops_before_disable_and_version(self):
        fake = FakeFel(corrupt_chunk=1)
        report = self.run_case(fake)
        self.assertFalse(report["passed"])
        self.assertFalse(report["upload_verified"])
        self.assertEqual(report["chunks_verified"], 1)
        self.assertEqual(fake.calls[-1][0][:3],
                         ["writel", lcd.WDT_CTRL, lcd.WDT_RELOAD])
        self.assertEqual(report["watchdog_state"], "armed-16s")
        self.assertEqual(report["device_state"], "unknown")

    def test_internal_usb_exit2_and_deadline_stop_all_followups(self):
        for mode in ("exit2_chunk", "timeout_chunk"):
            with self.subTest(mode=mode):
                out = self.root / mode
                fake = FakeFel(**{mode: 0})
                report = lcd.upload(Path("/fake/sunxi-fel"), "003:010", self.image,
                                    self.digest, self.spl, self.spl_digest, out, fake)
                self.assertFalse(report["passed"])
                self.assertFalse(report["upload_verified"])
                self.assertEqual(report["chunks_verified"], 0)
                self.assertEqual(fake.chunk_number, 1)
                self.assertEqual(fake.calls[-1][0][:3],
                                 ["writel", lcd.WDT_CTRL, lcd.WDT_RELOAD])
                self.assertEqual(fake.calls[-1][1], lcd.ARMED_DEADLINE)
                self.assertEqual(report["device_state"], "unknown")
                self.assertEqual(report["watchdog_state"], "armed-16s")

    def test_bad_header_hash_or_dram_size_prevents_any_dram_write(self):
        fake = FakeFel()
        bad = bytearray(self.image)
        bad[56:60] = b"BAD!"
        with self.assertRaisesRegex(ValueError, "magic"):
            lcd.upload(Path("/fake/sunxi-fel"), "003:010", bytes(bad),
                       hashlib.sha256(bad).hexdigest(), self.spl, self.spl_digest,
                       self.root / "bad", fake)
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            lcd.upload(Path("/fake/sunxi-fel"), "003:010", self.image,
                       "0" * 64, self.spl, self.spl_digest,
                       self.root / "hash", fake)
        self.assertEqual(fake.calls, [])

        fake = FakeFel(dram_mib=2048)
        report = lcd.upload(Path("/fake/sunxi-fel"), "003:010", self.image,
                            self.digest, self.spl, self.spl_digest,
                            self.root / "small-dram", fake)
        self.assertFalse(report["passed"])
        self.assertEqual(report["watchdog_state"], "not-armed")
        self.assertFalse(any("write" in call[0] for call in fake.calls))


if __name__ == "__main__":
    unittest.main()
