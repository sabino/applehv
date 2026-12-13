"""Original AArch32 display artifact build and no-overwrite contract."""

import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

from scripts.build_pinephone_a32_display_handoff import validate_image


ROOT = Path(__file__).resolve().parents[1]
BUILDER = ROOT / "scripts/build_pinephone_a32_display_handoff.py"


class A32DisplayBuildTests(unittest.TestCase):
    def test_build_manifest_isa_hash_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "artifact"
            command = [sys.executable, str(BUILDER), "--out", str(output)]
            subprocess.run(command, cwd=ROOT, check=True, capture_output=True)
            manifest = json.loads((output / "manifest.json").read_text())
            image = (output / manifest["image_file"]).read_bytes()
            elf = (output / "a32-display-handoff.elf").read_bytes()
            validate_image(elf, image)
            self.assertEqual(manifest["image_sha256"],
                             hashlib.sha256(image).hexdigest())
            self.assertEqual(manifest["entry_address"], 0x43000000)
            self.assertEqual(manifest["descriptor_address"], 0x43200000)
            self.assertFalse(manifest["physical_executed"])
            duplicate = subprocess.run(command, cwd=ROOT, capture_output=True)
            self.assertNotEqual(duplicate.returncode, 0)
            self.assertEqual((output / manifest["image_file"]).read_bytes(), image)

    def test_rejects_wrong_isa_and_entry(self):
        elf = bytearray(52)
        elf[:6] = b"\x7fELF\x01\x01"
        struct.pack_into("<H", elf, 18, 40)
        struct.pack_into("<I", elf, 24, 0x43000000)
        image = b"AARCH32 DISPLAY HANDOFF"
        with self.assertRaisesRegex(ValueError, "size"):
            validate_image(bytes(elf), image)
        image = b"AARCH32 DISPLAY HANDOFF" + b"\x00"
        validate_image(bytes(elf), image)
        struct.pack_into("<H", elf, 18, 183)
        with self.assertRaisesRegex(ValueError, "machine"):
            validate_image(bytes(elf), image)
        struct.pack_into("<H", elf, 18, 40)
        struct.pack_into("<I", elf, 24, 0x43000004)
        with self.assertRaisesRegex(ValueError, "entry"):
            validate_image(bytes(elf), image)


if __name__ == "__main__":
    unittest.main()
