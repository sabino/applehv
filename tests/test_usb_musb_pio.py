"""Original FS packet/stock-queue fixture; no silicon or Apple execution."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UsbMusbPioTests(unittest.TestCase):
    def test_actual_ack_ep0_phases_held_out_and_failed_flush(self):
        cc = shutil.which('cc')
        self.assertIsNotNone(cc)
        source = ROOT / 'platform/native/pinephone-xnu-usb'
        with tempfile.TemporaryDirectory(prefix='applehv-usb-pio-') as tmp:
            target = Path(tmp) / 'test'
            subprocess.run([cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(source),
                            str(ROOT / 'tests/usb_musb_pio_test.c'),
                            str(source / 'musb_pio.c'),
                            str(source / 'native_controller.c'),
                            str(source / 'transfers.c'), '-o', str(target)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_MUSB_PIO_PASS')
