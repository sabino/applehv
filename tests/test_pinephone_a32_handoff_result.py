"""Synthetic CPU, journal, and framebuffer acceptance for the A32 harness."""

import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

from scripts.run_pinephone_a32_display_handoff import (
    FB_SIZE, JOURNAL_SEED, VALID_EVENTS, validate_result,
)


ROOT = Path(__file__).resolve().parents[1]
GENERATOR = ROOT / "scripts/generate_pinephone_a32_payload_c.py"
SVC_REGISTERS = (
    "R00=00000000 R13=43100000 R14=430001bc R15=43000018\r\n"
    "PSR=800001d3 N--- A svc32\r\n"
)
EL2_REGISTERS = (
    " PC=0000000040081994 X00=0000000043200000\r\n"
    "PSTATE=800003c9 N--- EL2h FPCR=00000000\r\n"
)


def journal(events=VALID_EVENTS, *, latest=83):
    data = bytearray(JOURNAL_SEED)
    struct.pack_into("<I", data, 12, len(events))
    struct.pack_into("<I", data, 20, latest)
    for sequence, (kind, payload) in enumerate(events):
        struct.pack_into("<II", data, 32 + sequence * 8,
                         (kind << 24) | (payload & 0xffffff), sequence + 1)
    return bytes(data)


def framebuffer():
    pixels = bytearray(FB_SIZE)
    background = b"\x24\x14\x09\xff"
    foreground = b"\xfa\xf4\xe8\xff"
    for x, y, color in ((0, 0, background), (28, 0, foreground),
                        (28, 32, background), (24, 128, foreground),
                        (24, 160, background), (24, 192, foreground)):
        offset = (y * 720 + x) * 4
        pixels[offset:offset + 4] = color
    return bytes(pixels)


class A32HandoffResultTests(unittest.TestCase):
    def test_complete_positive_cpu_journal_and_pixels(self):
        self.assertTrue(validate_result(journal(), framebuffer(),
                                        SVC_REGISTERS, "valid"))
        for replacement in (
            journal(VALID_EVENTS[:-2], latest=82),
            journal(VALID_EVENTS[:3] + [(3, 7)] + VALID_EVENTS[4:]),
            journal(VALID_EVENTS[:-2] + [(1, 84), (3, 2)], latest=84),
        ):
            self.assertFalse(validate_result(replacement, framebuffer(),
                                             SVC_REGISTERS, "valid"))
        torn = bytearray(journal())
        struct.pack_into("<I", torn, 32 + 3 * 8 + 4, 0)
        self.assertFalse(validate_result(bytes(torn), framebuffer(),
                                         SVC_REGISTERS, "valid"))

    def test_cpu_and_pixel_mutations_fail_positive(self):
        raw = journal()
        pixels = framebuffer()
        for altered in (SVC_REGISTERS.replace("svc32", "EL2h"),
                        SVC_REGISTERS.replace("800001d3", "80000193"),
                        SVC_REGISTERS.replace("43000018", "40080018"),
                        SVC_REGISTERS.replace("43100000", "430ff000")):
            self.assertFalse(validate_result(raw, pixels, altered, "valid"))
        erased = bytearray(pixels)
        erased[(192 * 720 + 24) * 4:(192 * 720 + 25) * 4] = bytes(4)
        self.assertFalse(validate_result(raw, bytes(erased),
                                         SVC_REGISTERS, "valid"))

    def test_negative_requires_untouched_seed_zero_frame_and_el2(self):
        blank = bytes(FB_SIZE)
        for case in ("bad-hvc", "bad-descriptor", "bad-framebuffer"):
            self.assertTrue(validate_result(JOURNAL_SEED, blank,
                                            EL2_REGISTERS, case))
            changed = bytearray(JOURNAL_SEED)
            changed[40] = 1
            self.assertFalse(validate_result(bytes(changed), blank,
                                             EL2_REGISTERS, case))
            frame = bytearray(blank)
            frame[-1] = 1
            self.assertFalse(validate_result(JOURNAL_SEED, bytes(frame),
                                             EL2_REGISTERS, case))
            self.assertFalse(validate_result(JOURNAL_SEED, blank,
                                             SVC_REGISTERS, case))
        self.assertFalse(validate_result(JOURNAL_SEED, blank,
                                         EL2_REGISTERS, "unknown"))

    def test_generated_c_requires_expected_hash_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            blob = root / "input.bin"
            generated = root / "payload.c"
            blob.write_bytes(b"\x00\x7f\xff")
            digest = hashlib.sha256(blob.read_bytes()).hexdigest()
            args = [sys.executable, str(GENERATOR), str(blob),
                    str(generated), "--sha256", digest]
            subprocess.run(args, cwd=ROOT, check=True, capture_output=True)
            source = generated.read_text()
            self.assertIn(digest, source)
            self.assertIn("0x00, 0x7f, 0xff", source)
            self.assertNotEqual(subprocess.run(args, cwd=ROOT,
                                               capture_output=True).returncode, 0)
            self.assertEqual(generated.read_text(), source)
            bad = [*args[:-1], "0" * 64]
            self.assertNotEqual(subprocess.run(bad, cwd=ROOT,
                                               capture_output=True).returncode, 0)
            self.assertEqual(generated.read_text(), source)


if __name__ == "__main__":
    unittest.main()
