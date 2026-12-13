"""Original bounded serial PHY fixtures and ARM build; no hardware access."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class UsbPhySerialTests(unittest.TestCase):
    def test_exact_sequence_exclusivity_faults_and_sticky_reset_claim(self):
        compiler = shutil.which('cc')
        self.assertTrue(compiler, 'Host C compiler is required')
        with tempfile.TemporaryDirectory(prefix='applehv-phy-serial-') as directory:
            target = Path(directory) / 'test'
            result = subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra',
                '-Wpedantic', '-Werror', '-fsanitize=undefined',
                '-fno-sanitize-recover=all', '-I', str(SOURCE),
                str(ROOT / 'tests/usb_phy_serial_test.c'),
                str(SOURCE / 'phy_serial.c'), '-o', str(target)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = subprocess.run([str(target)], capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_PHY_SERIAL_PASS')

    def test_a53_arm_is_freestanding_without_imports(self):
        compiler, nm = map(shutil.which, ('clang', 'llvm-nm'))
        self.assertTrue(compiler and nm, 'Native cross-build tools are required')
        with tempfile.TemporaryDirectory(prefix='applehv-phy-serial-arm-') as directory:
            target = Path(directory) / 'serial.o'
            result = subprocess.run([compiler, '--target=armv8a-none-eabi',
                '-mcpu=cortex-a53', '-marm', '-mfloat-abi=soft', '-mfpu=none',
                '-ffixed-r9', '-ffreestanding', '-fno-builtin',
                '-fno-stack-protector', '-fno-pic', '-Os', '-Wall', '-Wextra',
                '-Werror', '-c', str(SOURCE / 'phy_serial.c'), '-o', str(target)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = subprocess.run([nm, '--undefined-only', str(target)],
                capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), '')
            result = subprocess.run([nm, '--defined-only', str(target)],
                check=True, capture_output=True, text=True, timeout=10)
            for name in ('ahv_usb_phy_serial_apply',
                         'ahv_usb_phy_serial_verify_command',
                         'ahv_usb_phy_serial_restore_command'):
                self.assertIn(' T ' + name, result.stdout)


if __name__ == '__main__':
    unittest.main()
