"""Synthetic read-only controller/mapping boundaries; no hardware."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class MusbObserveTests(unittest.TestCase):
    def test_native_clock_mapping_irq_restore_and_admission(self):
        source = ROOT / 'platform/native/pinephone-xnu-usb'
        with tempfile.TemporaryDirectory(prefix='applehv-clock-native-') as directory:
            target = Path(directory) / 'test'
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                '-DAHV_MUSB_OBSERVE_HOST_TEST', '-DAHV_USB_CLOCK_NATIVE_HOST_TEST',
                '-I', str(source), str(ROOT / 'tests/usb_clock_native_test.c'),
                str(source / 'clock_native.c'), str(source / 'clock_lease.c'),
                str(source / 'musb_observe.c'), '-o', str(target)],
                check=True, capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True, capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_CLOCK_NATIVE_PASS')

    def test_no_register_writes_or_access_behind_failed_mapping_and_clocks(self):
        source = ROOT / 'platform/native/pinephone-xnu-usb'
        with tempfile.TemporaryDirectory(prefix='applehv-musb-observe-') as directory:
            target = Path(directory) / 'test'
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                '-DAHV_MUSB_OBSERVE_HOST_TEST', '-I', str(source),
                str(ROOT / 'tests/usb_musb_observe_test.c'),
                str(source / 'musb_observe.c'), '-o', str(target)],
                check=True, capture_output=True, text=True)
            r = subprocess.run([str(target)], check=True, capture_output=True,
                               text=True, timeout=10)
            self.assertEqual(r.stdout.strip(), 'SYNTHETIC_MUSB_OBSERVE_PASS')
