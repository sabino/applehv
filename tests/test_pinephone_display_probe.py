"""Evidence controls for the CPU-executed RAM scanout diagnostic."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from run_pinephone_display_probe import frame_valid, serial_valid


class NativeDisplayEvidenceTests(unittest.TestCase):
    def test_requires_complete_unique_cpu_result(self):
        good = 'NATIVE_DISPLAY_A32_BEGIN\nNATIVE_DISPLAY_A32_PASS\n'
        self.assertTrue(serial_valid(good))
        for bad in (good + good, 'NATIVE_DISPLAY_A32_PASS\n',
                    good + 'NATIVE_DISPLAY_FAIL_GUARD\n',
                    good + 'NATIVE_DISPLAY_FAULT\n',
                    'NATIVE_DISPLAY_A32_PASS\nNATIVE_DISPLAY_A32_BEGIN\n', ''):
            self.assertFalse(serial_valid(bad))

    def test_checks_every_pixel_and_exact_frame_length(self):
        header = b'P6\n320 480\n255\n'
        top = b'\xff\0\0' * 160 + b'\0\xff\0' * 160
        bottom = b'\0\0\xff' * 160 + b'\xff\xff\xff' * 160
        frame = header + top * 240 + bottom * 240
        self.assertTrue(frame_valid(frame))
        damaged = bytearray(frame)
        damaged[len(header) + 481] ^= 1
        for bad in (bytes(damaged), frame[:-1], frame + b'\0',
                    frame.replace(b'320 480', b'480 320', 1)):
            self.assertFalse(frame_valid(bad))
