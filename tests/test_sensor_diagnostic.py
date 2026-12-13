"""Bounded original diagnostic fixtures, independent of shared native build."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SensorDiagnosticTests(unittest.TestCase):
    def test_native_mapping_contract_and_failures_before_mmio(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        source = ROOT / 'platform/native/pinephone-xnu-sensors'
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-mapping-') as directory:
            binary = Path(directory) / 'mapping'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            '-I', str(source), str(ROOT / 'tests/sensor_native_mapping_test.c'),
                            '-o', str(binary)], check=True, capture_output=True, text=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_SENSOR_MAPPING_PASS')

    def test_readonly_temporary_wake_and_cleanup_failure_gate(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        source = ROOT / 'platform/native/pinephone-xnu-sensors'
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-diagnostic-') as directory:
            binary = Path(directory) / 'diagnostic'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            '-I', str(source), str(ROOT / 'tests/sensor_diagnostic_test.c'),
                            str(source / 'a64_twi1.c'), str(source / 'mpu6050.c'),
                            str(source / 'mpu_diagnostic.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([str(binary)], capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_MPU_DIAGNOSTIC_PASS')


if __name__ == '__main__':
    unittest.main()
