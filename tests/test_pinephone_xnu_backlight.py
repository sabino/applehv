"""Host-check the board's PWM/PH10 backlight sequence."""

from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class PinePhoneBacklightTest(unittest.TestCase):
    def test_backlight_register_sequence(self):
        with tempfile.TemporaryDirectory() as temporary:
            binary = Path(temporary) / 'backlight-test'
            subprocess.run(
                ['cc', '-std=c17', '-Wall', '-Wextra', '-Werror',
                 str(ROOT / 'tests/native_backlight_test.c'),
                 str(ROOT / 'platform/native/pinephone-xnu-display/backlight.c'),
                 '-o', str(binary)], check=True)
            result = subprocess.run([str(binary)], check=True,
                                    capture_output=True, text=True)
            self.assertIn('native_backlight_test: PASS', result.stdout)


if __name__ == '__main__':
    unittest.main()
