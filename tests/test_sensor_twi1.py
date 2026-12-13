"""Bounded original TWI1 MMIO fault fixture; no physical phone is accessed."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SensorTwi1Tests(unittest.TestCase):
    def test_transaction_and_restore_faults(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        source = ROOT / 'platform/native/pinephone-xnu-sensors'
        with tempfile.TemporaryDirectory(prefix='applehv-twi1-') as directory:
            target = Path(directory) / 'test'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(source),
                            str(ROOT / 'tests/sensor_twi1_test.c'),
                            str(source / 'a64_twi1.c'), str(source / 'mpu6050.c'),
                            '-o', str(target)], check=True,
                           capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_TWI1_FAULTS_PASS')
