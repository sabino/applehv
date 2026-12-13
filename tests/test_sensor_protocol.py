"""Direct C fixtures keep sensor work independent of the shared native build."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SensorProtocolTests(unittest.TestCase):
    def test_synthetic_protocol_faults_and_cleanup(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler, 'C compiler is required by make test')
        source = ROOT / 'platform/native/pinephone-xnu-sensors'
        with tempfile.TemporaryDirectory(prefix='applehv-sensors-') as temporary:
            binary = Path(temporary) / 'sensor-tests'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(source),
                            str(ROOT / 'tests/sensor_protocol_test.c'),
                            str(source / 'mpu6050.c'), str(source / 'stk33xx.c'),
                            str(source / 'vibrator.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([str(binary)], check=True,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_SENSOR_PROTOCOL_PASS')


if __name__ == '__main__':
    unittest.main()
