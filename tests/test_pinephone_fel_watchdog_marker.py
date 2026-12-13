"""Check the optional A64 blue marker artifact and reject malformed binaries."""

import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

from scripts.build_pinephone_fel_watchdog_marker import validate_marker


ROOT = Path(__file__).resolve().parents[1]
BUILDER = ROOT / "scripts/build_pinephone_fel_watchdog_marker.py"


class PinePhoneFelWatchdogMarkerTest(unittest.TestCase):
    def test_built_marker_and_rejected_mutations(self):
        if not all(shutil.which(name) for name in
                   ("clang", "ld.lld", "llvm-objcopy", "llvm-objdump")):
            self.skipTest("LLVM build tools unavailable")
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory) / "build"
            subprocess.run([sys.executable, str(BUILDER), "--out", str(out)],
                           cwd=ROOT, check=True, capture_output=True, text=True)
            manifest = json.loads((out / "manifest.json").read_text())
            image = (out / manifest["image_file"]).read_bytes()
            elf = (out / "fel-watchdog-marker.elf").read_bytes()
            validate_marker(elf, image)
            self.assertEqual(manifest["kind"], "pinephone-a64-fel-watchdog-blue-marker")
            self.assertEqual((manifest["load_address"], manifest["entry_address"]),
                             (0x43000000, 0x43000000))
            self.assertEqual(manifest["image_size"], len(image))
            self.assertFalse(manifest["watchdog_armed_by_image"])
            self.assertFalse(manifest["physical_executed"])
            self.assertEqual(manifest["image_sha256"], hashlib.sha256(image).hexdigest())
            disassembly = (out / "disassembly.txt").read_text()
            self.assertIn("str\tw1, [x0]", disassembly)
            self.assertIn("b\t0x43000038", disassembly)
            self.assertNotIn("\tret", disassembly)
            for name, digest in manifest["source_sha256"].items():
                self.assertEqual(hashlib.sha256((ROOT / name).read_bytes()).hexdigest(), digest)

            for value in (0x01C20874, 0x000FFF00, 0x00011100,
                          0x52A00382, 0x320C0021):
                broken = bytearray(image)
                pos = broken.index(struct.pack("<I", value))
                broken[pos] ^= 1
                with self.subTest(literal=value), self.assertRaises(ValueError):
                    validate_marker(elf, bytes(broken))
            broken = bytearray(image)
            pos = broken.index(struct.pack("<II", 0xD503205F, 0x17FFFFFF))
            broken[pos] ^= 1
            with self.assertRaises(ValueError):
                validate_marker(elf, bytes(broken))
            duplicate = subprocess.run(
                [sys.executable, str(BUILDER), "--out", str(out)], cwd=ROOT,
                capture_output=True, text=True)
            self.assertNotEqual(duplicate.returncode, 0)


if __name__ == "__main__":
    unittest.main()
