"""Build the original secure EL3 wrapper without a guest or device."""

import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
BUILDER = ROOT / "platform/baremetal/pinephone-secure-kernel-entry/build.py"


class SecureKernelEntryBuildTests(unittest.TestCase):
    def test_entry_footprint_reset_and_separate_a32_extraction(self):
        if not all(shutil.which(name) for name in
                   ("clang", "ld.lld", "llvm-objcopy", "llvm-nm")):
            self.skipTest("AArch64 LLVM build tools unavailable")
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            tail = struct.pack("<9I", 0xe59fd010, 0xe59f0010,
                               0xe59f1010, 0xe12fff11, 0xe320f002,
                               0xeafffffd, 0x40310000, 0x50100000,
                               0x50001000)
            old_image = root / "synthetic-prior-Image"
            old_image.write_bytes(bytes(0x180000) + tail)
            built = []
            for index in (1, 2):
                output = root / f"build-{index}"
                command = [sys.executable, str(BUILDER), "--out", str(output),
                           "--a32-image", str(old_image)]
                subprocess.run(command, cwd=ROOT, check=True, capture_output=True)
                built.append((output, command))
                wrapper = (output / "secure-entry.bin").read_bytes()
                reset = (output / "reset.bin").read_bytes()
                elf = (output / "secure-entry.elf").read_bytes()
                manifest = json.loads((output / "manifest.json").read_text())
                self.assertEqual(manifest["load_address"], 0x40080000)
                self.assertEqual(manifest["aarch32_entry_address"], 0x40200000)
                self.assertEqual(manifest["wrapper_sha256"],
                                 hashlib.sha256(wrapper).hexdigest())
                self.assertEqual(manifest["a32_extraction"]["sha256"],
                                 hashlib.sha256(tail).hexdigest())
                self.assertEqual((output / "a32-entry.bin").read_bytes(), tail)
                self.assertEqual(reset, struct.pack("<IIQ", 0x58000040,
                                                    0xd61f0000, 0x40080000))
                self.assertEqual(elf[:6], b"\x7fELF\x02\x01")
                self.assertEqual(struct.unpack_from("<H", elf, 18)[0], 183)
                self.assertEqual(struct.unpack_from("<Q", elf, 24)[0],
                                 0x40080000)
                self.assertTrue(0 < len(wrapper) < 0x180000)
                symbols = subprocess.check_output(
                    ["llvm-nm", "-n", str(output / "secure-entry.elf")], text=True)
                self.assertIn("ahv_el3_ns_timer_prepare", symbols)
            self.assertEqual(hashlib.sha256((built[0][0] / "secure-entry.bin").read_bytes()).digest(),
                             hashlib.sha256((built[1][0] / "secure-entry.bin").read_bytes()).digest())
            duplicate = subprocess.run(built[0][1], cwd=ROOT, capture_output=True)
            self.assertNotEqual(duplicate.returncode, 0)
            self.assertEqual((built[0][0] / "a32-entry.bin").read_bytes(), tail)


if __name__ == "__main__":
    unittest.main()
