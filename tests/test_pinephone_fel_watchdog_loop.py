"""Verify the inert reset64 target before any physical watchdog experiment."""

import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

from scripts.build_pinephone_fel_watchdog_loop import validate_payload


ROOT = Path(__file__).resolve().parents[1]
BUILDER = ROOT / "scripts/build_pinephone_fel_watchdog_loop.py"


class PinePhoneFelWatchdogLoopTest(unittest.TestCase):
    def test_validator_rejects_wrong_isa_entry_and_escape(self):
        elf = bytearray(0x40)
        elf[:6] = b"\x7fELF\x02\x01"
        struct.pack_into("<H", elf, 18, 183)
        struct.pack_into("<Q", elf, 24, 0x43000000)
        loop = struct.pack("<II", 0xD503205F, 0x17FFFFFF)
        validate_payload(bytes(elf), loop)
        for offset, fmt, value in ((4, "B", 1), (18, "H", 40),
                                   (24, "Q", 0x43001000)):
            broken = bytearray(elf)
            struct.pack_into("<" + fmt, broken, offset, value)
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                validate_payload(bytes(broken), loop)
        for broken in (loop + b"\x00\x00\x00\x00",
                       struct.pack("<II", 0xD503205F, 0x14000000),
                       struct.pack("<II", 0xD503207F, 0x17FFFFFF)):
            with self.subTest(payload=broken.hex()), self.assertRaises(ValueError):
                validate_payload(bytes(elf), broken)

    def test_build_is_exact_and_rejects_reuse(self):
        if not all(shutil.which(name) for name in
                   ("clang", "ld.lld", "llvm-objcopy", "llvm-objdump")):
            self.skipTest("LLVM build tools unavailable")
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory) / "build"
            subprocess.run([sys.executable, str(BUILDER), "--out", str(out)],
                           cwd=ROOT, check=True, capture_output=True, text=True)
            manifest = json.loads((out / "manifest.json").read_text())
            image = (out / manifest["image_file"]).read_bytes()
            self.assertEqual(image, struct.pack("<II", 0xD503205F, 0x17FFFFFF))
            self.assertEqual(manifest["kind"], "pinephone-a64-fel-watchdog-loop")
            self.assertEqual((manifest["load_address"], manifest["entry_address"],
                              manifest["image_size"]), (0x43000000, 0x43000000, 8))
            self.assertTrue(manifest["requires_initialized_dram"])
            self.assertFalse(manifest["watchdog_armed_by_image"])
            self.assertFalse(manifest["physical_executed"])
            self.assertEqual(manifest["image_sha256"], hashlib.sha256(image).hexdigest())
            for name, digest in manifest["source_sha256"].items():
                self.assertEqual(hashlib.sha256((ROOT / name).read_bytes()).hexdigest(), digest)
            duplicate = subprocess.run(
                [sys.executable, str(BUILDER), "--out", str(out)], cwd=ROOT,
                capture_output=True, text=True)
            self.assertNotEqual(duplicate.returncode, 0)
            self.assertEqual((out / manifest["image_file"]).read_bytes(), image)


if __name__ == "__main__":
    unittest.main()
