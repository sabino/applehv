"""Original PHY0 lease fixtures and freestanding build; no hardware access."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class UsbPhyLeaseTests(unittest.TestCase):
    def test_admission_adoption_status_and_failure_ownership(self):
        compiler = shutil.which('cc')
        self.assertTrue(compiler, 'Host C compiler is required')
        with tempfile.TemporaryDirectory(prefix='applehv-phy-lease-') as directory:
            target = Path(directory) / 'test'
            result = subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra',
                '-Wpedantic', '-Werror', '-fsanitize=undefined',
                '-fno-sanitize-recover=all', '-I', str(SOURCE),
                str(ROOT / 'tests/usb_phy_lease_test.c'),
                str(SOURCE / 'phy_lease.c'), '-o', str(target)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = subprocess.run([str(target)], capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(),
                'usb PHY0 lease tests passed: admission/adoption/W1C/ownership/faults')

    def test_a53_arm_is_freestanding_without_imports(self):
        compiler, nm = map(shutil.which, ('clang', 'llvm-nm'))
        self.assertTrue(compiler and nm, 'Native cross-build tools are required')
        with tempfile.TemporaryDirectory(prefix='applehv-phy-arm-') as directory:
            target = Path(directory) / 'phy.o'
            result = subprocess.run([compiler, '--target=armv8a-none-eabi',
                '-mcpu=cortex-a53', '-marm', '-mfloat-abi=soft', '-mfpu=none',
                '-ffixed-r9', '-ffreestanding', '-fno-builtin',
                '-fno-stack-protector', '-fno-pic', '-Os', '-Wall', '-Wextra',
                '-Werror', '-c', str(SOURCE / 'phy_lease.c'), '-o', str(target)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = subprocess.run([nm, '--undefined-only', str(target)],
                capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), '')
            result = subprocess.run([nm, '--defined-only', str(target)],
                check=True, capture_output=True, text=True, timeout=10)
            for name in ('ahv_usb_phy_acquire', 'ahv_usb_phy_verify',
                         'ahv_usb_phy_verify_hardware', 'ahv_usb_phy_dispose'):
                self.assertIn(' T ' + name, result.stdout)


if __name__ == '__main__':
    unittest.main()
