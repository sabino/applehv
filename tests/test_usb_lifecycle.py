"""Unpublished original controller lifecycle fault fixture."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UsbLifecycleTests(unittest.TestCase):
    def test_allocation_start_unwind_and_retained_cleanup_failure(self):
        cc = shutil.which('cc')
        self.assertIsNotNone(cc)
        source = ROOT / 'platform/native/pinephone-xnu-usb'
        with tempfile.TemporaryDirectory(prefix='applehv-usb-lifecycle-') as tmp:
            target = Path(tmp) / 'test'
            subprocess.run([cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(source),
                            str(ROOT / 'tests/usb_lifecycle_test.c'),
                            str(source / 'lifecycle.c'), '-o', str(target)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_LIFECYCLE_PASS')
