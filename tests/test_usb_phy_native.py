"""Native PHY0 adapter with exact clock code and synthetic MMIO; no hardware."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class UsbPhyNativeTests(unittest.TestCase):
    def test_mapping_irq_cable_truth_and_cleanup_ownership(self):
        compiler = shutil.which('cc')
        self.assertTrue(compiler, 'Host C compiler is required')
        with tempfile.TemporaryDirectory(prefix='applehv-phy-native-') as directory:
            target = Path(directory) / 'test'
            result = subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra',
                '-Wpedantic', '-Werror', '-fsanitize=undefined',
                '-fno-sanitize-recover=all', '-DAHV_USB_PHY_NATIVE_HOST_TEST',
                '-DAHV_USB_CLOCK_NATIVE_HOST_TEST', '-I', str(SOURCE),
                str(ROOT / 'tests/usb_phy_native_test.c'),
                *[str(SOURCE / name) for name in ('phy_native.c', 'phy_lease.c',
                                                'clock_native.c', 'clock_lease.c')],
                '-o', str(target)], capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = subprocess.run([str(target)], capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_PHY_NATIVE_PASS')

    def test_a53_native_closure_has_no_undefined_imports(self):
        compiler, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(compiler and linker and nm, 'Native cross-build tools are required')
        with tempfile.TemporaryDirectory(prefix='applehv-phy-native-arm-') as directory:
            out = Path(directory)
            objects = []
            for name in ('phy_native.c', 'phy_lease.c', 'clock_native.c',
                         'clock_lease.c', 'musb_observe.c'):
                target = out / (name + '.o')
                result = subprocess.run([compiler, '--target=armv8a-none-eabi',
                    '-mcpu=cortex-a53', '-marm', '-mfloat-abi=soft', '-mfpu=none',
                    '-ffixed-r9', '-ffreestanding', '-fno-builtin',
                    '-fno-stack-protector', '-fno-pic', '-Os', '-Wall', '-Wextra',
                    '-Werror', '-c', str(SOURCE / name), '-o', str(target)],
                    capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stderr)
                objects.append(str(target))
            combined = out / 'phy.o'
            subprocess.run([linker, '-r', *objects, '-o', str(combined)],
                           check=True, capture_output=True, text=True, timeout=30)
            result = subprocess.run([nm, '--undefined-only', str(combined)],
                capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), '')
            result = subprocess.run([nm, '--defined-only', str(combined)],
                check=True, capture_output=True, text=True, timeout=10)
            for name in ('ahv_usb_phy_native_acquire', 'ahv_usb_phy_native_verify',
                         'ahv_usb_phy_native_verify_hardware',
                         'ahv_usb_phy_native_cleanup', 'ahv_usb_phy_native_report'):
                self.assertIn(' T ' + name, result.stdout)


if __name__ == '__main__':
    unittest.main()
