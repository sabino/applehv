from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SensorLifecycleTests(unittest.TestCase):
    def test_client_interval_poll_shutdown_and_retained_cleanup(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        source = ROOT / 'platform/native/pinephone-xnu-sensors'
        with tempfile.TemporaryDirectory(prefix='applehv-accel-') as directory:
            target = Path(directory) / 'test'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(source),
                            str(ROOT / 'tests/sensor_lifecycle_test.c'),
                            str(source / 'accel_lifecycle.c'), str(source / 'mpu6050.c'),
                            '-o', str(target)], check=True,
                           capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_ACCEL_LIFECYCLE_PASS')
