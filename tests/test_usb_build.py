from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.usb_build import SOURCE, SOURCES, build_usb_candidate
from applehv.usb_bindings import emit_usb_header
from tests import test_usb_bindings as binding_fixtures


class UsbBuildTests(unittest.TestCase):
    def test_wrong_original_identity_creates_nothing(self):
        with tempfile.TemporaryDirectory(prefix='applehv-usb-identity-') as directory:
            root = Path(directory)
            kernel = root / 'kernel'; kernel.write_bytes(b'synthetic counterfeit')
            with self.assertRaises(ValueError):
                build_usb_candidate(kernel, root / 'output')
            self.assertFalse((root / 'output').exists())

    def test_original_native_probe_is_freestanding(self):
        clang, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(clang and linker and nm, 'Native cross-build tools are required')
        p, _, read = binding_fixtures.UsbBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-native-usb-') as directory:
            output = Path(directory)
            (output / 'usb_abi.h').write_text(emit_usb_header(p, read))
            objects = []
            for name in SOURCES:
                target = output / (name + '.o')
                result = subprocess.run([clang, '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                    '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                    '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-Os',
                    '-Wall', '-Wextra', '-Werror', '-I', str(SOURCE), '-I', str(output),
                    '-c', str(SOURCE / name), '-o', str(target)], capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                objects.append(str(target))
            module = output / 'usb.o'
            subprocess.run([linker, '-r', *objects, '-o', str(module)], check=True,
                           capture_output=True, text=True)
            self.assertEqual(subprocess.run([nm, '--undefined-only', str(module)],
                             check=True, capture_output=True, text=True).stdout.strip(), '')
            symbols = subprocess.run([nm, '--defined-only', str(module)], check=True,
                                      capture_output=True, text=True).stdout
            for name in ('ahv_usb_lifecycle_probe', 'ahv_usb_probe_cleanup', 'ahv_usb_probe_report',
                         'ahv_usb_clock_acquire', 'ahv_usb_clock_verify', 'ahv_usb_clock_dispose',
                         'ahv_usb_phy_native_acquire', 'ahv_musb_pio_poll',
                         'ahv_usb_native_transport_start', 'ahv_usb_native_transport_poll',
                         'ahv_usb_native_timer_start', 'ahv_usb_native_timer_cleanup'):
                self.assertIn(' T ' + name, symbols)


if __name__ == '__main__':
    unittest.main()
