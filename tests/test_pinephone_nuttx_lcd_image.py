"""Independent Image, gzip and ELF checks for the LCD build artifact."""

import gzip
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from check_pinephone_nuttx_lcd_image import check  # noqa: E402


class PinePhoneNuttXLcdImageTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.raw = self.root / "nuttx.bin"
        self.packed = self.root / "Image.gz"
        self.elf = self.root / "nuttx"
        self.image = bytearray(256)
        struct.pack_into("<QQQ", self.image, 8, 0x480000, 0x1000, 0xA)
        self.image[56:60] = b"ARMd"
        self.save_image()
        elf = bytearray(0x200)
        elf[:6] = b"\x7fELF\x02\x01"
        struct.pack_into("<H", elf, 18, 183)
        struct.pack_into("<Q", elf, 24, 0x40080000)
        struct.pack_into("<Q", elf, 32, 64)
        struct.pack_into("<HH", elf, 54, 56, 1)
        struct.pack_into("<I", elf, 64, 1)
        struct.pack_into("<QQQQQ", elf, 72, 0x100, 0x40080000,
                         0x40080000, 256, 0x1000)
        elf[0x100:0x200] = self.image
        self.elf.write_bytes(elf)

    def save_image(self):
        self.raw.write_bytes(self.image)
        self.packed.write_bytes(gzip.compress(self.image, mtime=0))

    def test_valid_image_and_no_overwrite_report(self):
        report = check(self.raw, self.packed, self.elf)
        self.assertFalse(report["physical_executed"])
        self.assertEqual(report["entry"], "0x40080000")
        out = self.root / "report.json"
        command = [sys.executable, str(ROOT / "scripts/check_pinephone_nuttx_lcd_image.py"),
                   "--raw", str(self.raw), "--gzip", str(self.packed),
                   "--elf", str(self.elf), "--out", str(out)]
        subprocess.run(command, check=True, capture_output=True)
        original = out.read_bytes()
        self.assertEqual(json.loads(original)["raw_bytes"], 256)
        self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
        self.assertEqual(out.read_bytes(), original)

    def test_rejects_wrong_offset_and_payload(self):
        struct.pack_into("<Q", self.image, 8, 0x80000)
        self.save_image()
        with self.assertRaisesRegex(ValueError, "offset or flags"):
            check(self.raw, self.packed, self.elf)
        struct.pack_into("<Q", self.image, 8, 0x480000)
        self.save_image()
        self.packed.write_bytes(gzip.compress(bytes(256), mtime=0))
        with self.assertRaisesRegex(ValueError, "payload differs"):
            check(self.raw, self.packed, self.elf)

    def test_rejects_elf_mismatch_and_excessive_extent(self):
        elf = bytearray(self.elf.read_bytes())
        struct.pack_into("<Q", elf, 24, 0x40480000)
        self.elf.write_bytes(elf)
        with self.assertRaisesRegex(ValueError, "entry"):
            check(self.raw, self.packed, self.elf)
        struct.pack_into("<Q", elf, 24, 0x40080000)
        self.elf.write_bytes(elf)
        struct.pack_into("<Q", self.image, 16, 0x10000000)
        self.save_image()
        with self.assertRaisesRegex(ValueError, "64 MiB bound"):
            check(self.raw, self.packed, self.elf)


if __name__ == "__main__":
    unittest.main()
