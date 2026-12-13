"""Exercise bounded polled TWI register reads and stuck-bus recovery."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-input'


class Twi0ProbeTests(unittest.TestCase):
    def test_register_reads_and_timeout_recovery(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('host C compiler unavailable')
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'twi0-probe-test'
            subprocess.run([
                compiler, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                '-I', str(SOURCE), str(ROOT / 'tests/twi0_probe_test.c'),
                str(SOURCE / 'twi0_probe.c'), '-o', str(output),
            ], check=True, cwd=ROOT)
            result = subprocess.run([str(output)], check=True,
                                    capture_output=True, text=True)
            self.assertIn('twi0_probe_test: PASS', result.stdout)


if __name__ == '__main__':
    unittest.main()
