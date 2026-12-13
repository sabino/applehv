"""Original native stream entry/ABI fixtures; no phone or Apple inputs."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-sensors'


class SensorPollNativeTests(unittest.TestCase):
    def test_native_entries_actual_diagnostic_and_cleanup_guards(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        with tempfile.TemporaryDirectory(prefix='applehv-native-poll-host-') as directory:
            target = Path(directory) / 'test'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                            '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            '-DAHV_SENSOR_POLL_HOST_TEST=1', '-I', str(SOURCE),
                            str(ROOT / 'tests/sensor_poll_native_test.c'),
                            *(str(SOURCE / name) for name in
                              ('sensor_poll_native.c', 'diagnostic_poll.c',
                               'mpu_diagnostic.c', 'a64_twi1.c', 'mpu6050.c')),
                            '-o', str(target)], check=True, capture_output=True, text=True)
            for case in ('idle', 'stream', 'foreign', 'clock', 'busy', 'fault', 'irq'):
                with self.subTest(case=case):
                    result = subprocess.run([str(target), case], check=True,
                                            capture_output=True, text=True, timeout=10)
                    self.assertEqual(result.stdout.strip(), 'SYNTHETIC_SENSOR_POLL_NATIVE_PASS')
