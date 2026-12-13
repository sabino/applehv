"""Focused guard tests for the isolated A32 payload embedding step."""

import hashlib
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / "scripts/generate_pinephone_a32_payload_c.py"


class PayloadEmbeddingTest(unittest.TestCase):
    def test_exact_bytes_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "probe.bin"
            output = root / "probe.c"
            blob = bytes((0, 1, 127, 128, 255))
            source.write_bytes(blob)
            digest = hashlib.sha256(blob).hexdigest()
            argv = [sys.executable, str(SCRIPT), str(source), str(output),
                    "--sha256", digest]
            subprocess.run(argv, check=True, capture_output=True, text=True)
            rendered = output.read_text()
            self.assertIn(digest, rendered)
            self.assertIn("0x00, 0x01, 0x7f, 0x80, 0xff", rendered)
            self.assertIn("ahv_a32_payload_bytes = 5u", rendered)
            self.assertNotEqual(subprocess.run(argv, capture_output=True).returncode, 0)
            self.assertEqual(output.read_text(), rendered)

    def test_mismatched_hash_and_oversize_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "probe.bin"
            output = root / "probe.c"
            source.write_bytes(b"test")
            argv = [sys.executable, str(SCRIPT), str(source), str(output),
                    "--sha256", "0" * 64]
            self.assertNotEqual(subprocess.run(argv, capture_output=True).returncode, 0)
            self.assertFalse(output.exists())
            source.write_bytes(b"x" * 0x10001)
            argv[-1] = hashlib.sha256(source.read_bytes()).hexdigest()
            self.assertNotEqual(subprocess.run(argv, capture_output=True).returncode, 0)
            self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
