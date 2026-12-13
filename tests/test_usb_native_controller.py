"""Original finite stock-controller/transport boundary; no device access."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UsbNativeControllerTests(unittest.TestCase):
    def test_admission_delayed_completion_and_retained_failed_drain(self):
        cc = shutil.which('cc')
        self.assertIsNotNone(cc)
        source = ROOT / 'platform/native/pinephone-xnu-usb'
        with tempfile.TemporaryDirectory(prefix='applehv-usb-controller-') as tmp:
            target = Path(tmp) / 'test'
            subprocess.run([cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(source),
                            str(ROOT / 'tests/usb_native_controller_test.c'),
                            str(source / 'native_controller.c'),
                            str(source / 'transfers.c'), '-o', str(target)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_NATIVE_CONTROLLER_PASS')
