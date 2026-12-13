"""Disconnected publication wrapper fault fixture; no Apple/device execution."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UsbPublicationTrialTests(unittest.TestCase):
    def test_safe_transport_deadline_and_no_unproven_cleanup_success(self):
        cc = shutil.which('cc')
        self.assertIsNotNone(cc)
        source = ROOT / 'platform/native/pinephone-xnu-usb'
        with tempfile.TemporaryDirectory(prefix='applehv-usb-publication-trial-') as tmp:
            output = Path(tmp)
            (output / 'trial_abi.h').write_text(
                '#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + '0' * 40 + '"\n')
            target = output / 'test'
            command = [cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all',
                            '-DAHV_USB_PUBLICATION_TRIAL_HOST_TEST',
                            '-I', str(source), '-I', str(output),
                            str(ROOT / 'tests/usb_publication_trial_test.c'),
                            str(source / 'native_publication_trial.c'),
                            '-o', str(target)]
            for seconds in (30, 80):
                subprocess.run(command + [f'-DAHV_USB_PUBLICATION_POLL_SECONDS={seconds}',
                                          f'-DAHV_TEST_POLL_SECONDS={seconds}'],
                               check=True, capture_output=True, text=True)
                for scenario in range(5):
                    with self.subTest(seconds=seconds, scenario=scenario):
                        result = subprocess.run([str(target), str(scenario)], check=True,
                                                capture_output=True, text=True, timeout=10)
                        self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_PUBLICATION_TRIAL_PASS')
            for seconds in (0, 91):
                result = subprocess.run(command + [f'-DAHV_USB_PUBLICATION_POLL_SECONDS={seconds}'],
                                        capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('Disconnected publication polling', result.stderr)
