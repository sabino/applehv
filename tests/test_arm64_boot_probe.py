"""Acceptance checks for a bounded early boot result and Image header."""
import importlib.util
from pathlib import Path
import struct
import unittest

path = Path(__file__).resolve().parents[1] / 'scripts/run_arm64_boot_probe.py'
spec = importlib.util.spec_from_file_location('arm64_boot_probe', path)
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


class Arm64BootProbeTest(unittest.TestCase):
    def test_image_header_rejects_truncation_and_wrong_size(self):
        image = bytearray(80)
        struct.pack_into('<QQQ', image, 8, 0x80000, len(image), 8)
        image[56:60] = b'ARM\x64'
        self.assertTrue(probe.validate_image(image))
        self.assertFalse(probe.validate_image(image[:60]))
        image[16] = 0
        self.assertFalse(probe.validate_image(image))

    def test_serial_needs_board_and_completed_probe(self):
        valid = ('APPLEHV_ARM64_BOOT_PROBE v1\nBOARD=QEMU_VIRT\n'
                 'CURRENT_EL=0x0000000000000008\nMIDR=0x1\nMPIDR=0x0\n'
                 'FDT=0x40000000\nBOOT_PROBE_PASS\n')
        self.assertTrue(probe.validate_output(valid))
        self.assertFalse(probe.validate_output(valid.replace('BOARD=QEMU_VIRT', 'BOARD=PINEPHONE')))
        self.assertFalse(probe.validate_output(valid.replace('BOOT_PROBE_PASS\n', '')))
        self.assertFalse(probe.validate_output(valid + 'BOOT_PROBE_PASS\n'))


if __name__ == '__main__':
    unittest.main()
