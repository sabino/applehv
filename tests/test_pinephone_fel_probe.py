"""Validate the built FEL probe's SRAM and return ABI before device use."""

import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
BUILDER = ROOT / "scripts/build_pinephone_fel_probe.py"


class PinePhoneFelProbeTest(unittest.TestCase):
    def setUp(self):
        if not all(shutil.which(name) for name in
                   ("clang", "ld.lld", "llvm-objcopy", "llvm-objdump")):
            self.skipTest("LLVM build tools unavailable")

    def test_binary_and_manifest_contract(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory) / "build"
            subprocess.run([sys.executable, str(BUILDER), "--out", str(out)],
                           cwd=ROOT, check=True, capture_output=True)
            manifest = json.loads((out / "manifest.json").read_text())
            data = (out / manifest["image_file"]).read_bytes()
            words = struct.unpack("<" + "I" * (len(data) // 4), data)
            self.assertEqual(manifest["schema_version"], 1)
            self.assertEqual(manifest["kind"], "pinephone-a64-fel-led-probe")
            self.assertEqual((manifest["load_address"],
                              manifest["entry_address"],
                              manifest["max_size"]), (0x10000, 0x10000, 0x1000))
            self.assertFalse(manifest["physical_executed"])
            self.assertEqual(manifest["image_size"], len(data))
            self.assertLess(len(data), 0x1000)
            self.assertEqual(manifest["image_sha256"],
                             hashlib.sha256(data).hexdigest())
            self.assertIn(0x01C20874, words)  # PD_CFG2, not a PMIC address
            self.assertIn(0x000FFF00, words)  # only PD18..20 mode nibbles
            self.assertIn(0x00011100, words)  # output mode for those pins
            self.assertEqual(words.count(0xF57FF04F), 2)  # DSB before return
            self.assertEqual(words[-4], 0xE12FFF1E)  # bx lr before literals
            text = (out / "disassembly.txt").read_text()
            self.assertIn("mov\tr2, #4194304", text)  # bounded delay
            instruction_lines = [line for line in text.splitlines()
                                 if re.match(r"^\s*[0-9a-f]+:\s", line)]
            self.assertFalse(any("\tbl\t" in line or "\tblx\t" in line
                                 for line in instruction_lines))
            self.assertFalse(any("sp" in line or any(
                f"r{number}" in line for number in range(4, 12))
                for line in instruction_lines))
            self.assertEqual(sum("str\tr1, [r0]" in line
                                 for line in instruction_lines), 3)
            for name, digest in manifest["source_sha256"].items():
                self.assertEqual(hashlib.sha256((ROOT / name).read_bytes()).hexdigest(),
                                 digest)
            duplicate = subprocess.run(
                [sys.executable, str(BUILDER), "--out", str(out)], cwd=ROOT,
                capture_output=True, text=True)
            self.assertNotEqual(duplicate.returncode, 0)
            self.assertEqual((out / manifest["image_file"]).read_bytes(), data)


if __name__ == "__main__":
    unittest.main()
