"""Original portable request/FIFO fault fixture; no phone access."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UsbTransferTests(unittest.TestCase):
    def test_packets_ownership_reentrancy_and_finite_fifos(self):
        cc = shutil.which('cc')
        self.assertIsNotNone(cc)
        source = ROOT / 'platform/native/pinephone-xnu-usb'
        with tempfile.TemporaryDirectory(prefix='applehv-usb-transfers-') as tmp:
            target = Path(tmp) / 'test'
            subprocess.run([cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(source),
                            str(ROOT / 'tests/usb_transfers_test.c'),
                            str(source / 'transfers.c'), '-o', str(target)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_TRANSFERS_PASS')
