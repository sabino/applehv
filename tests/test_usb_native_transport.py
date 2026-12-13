"""Explicit USB parent admission and recovery ownership; no hardware execution."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.usb_bindings import emit_usb_header
from tests import test_usb_bindings as binding_fixtures

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'
NATIVE_SOURCES = ('native_transport.c', 'musb_pio.c', 'phy_serial.c', 'phy_native.c', 'phy_lease.c',
                  'clock_native.c', 'clock_lease.c', 'musb_observe.c',
                  'native_controller.c', 'native_publication.c', 'transfers.c',
                  'usb_mem.c')


class UsbNativeTransportTests(unittest.TestCase):
    def test_mapping_cable_gate_and_retained_publication_ownership(self):
        compiler = shutil.which('cc')
        self.assertTrue(compiler, 'Host C compiler is required')
        scenarios = ('mapping-null', 'mapping-unaligned', 'mapping-device',
                     'unknown-start', 'invalid-start', 'absent-start',
                     'clock-partial', 'clock-foreign', 'phy-partial', 'pending',
                     'reset-setup', 'cable-fall', 'unknown-connected', 'clock-loss',
                     'power-write', 'publication-unowned', 'publication-owned',
                     'irq-context', 'mmio-guards', 'serial-foreign',
                     'serial-no-pulse', 'serial-ambiguous-pulse', 'serial-revoked')
        with tempfile.TemporaryDirectory(prefix='applehv-usb-parent-') as directory:
            target = Path(directory) / 'test'
            result = subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra',
                '-Wpedantic', '-Werror', '-fsanitize=undefined',
                '-fno-sanitize-recover=all', '-DAHV_USB_TRANSPORT_HOST_TEST',
                '-I', str(SOURCE), str(ROOT / 'tests/usb_native_transport_test.c'),
                *[str(SOURCE / name) for name in ('native_transport.c', 'musb_pio.c',
                                                'phy_serial.c', 'native_controller.c', 'transfers.c')],
                '-o', str(target)], capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            for scenario in scenarios:
                with self.subTest(scenario=scenario):
                    result = subprocess.run([str(target), scenario],
                        capture_output=True, text=True, timeout=10)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_NATIVE_TRANSPORT_PASS')

    def test_a53_actual_module_closure_has_no_undefined_imports(self):
        compiler, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(compiler and linker and nm, 'Native cross-build tools are required')
        # Synthetic binding bytes keep the repository test independent of
        # preserved proprietary firmware. The C modules are all real sources.
        profile, _, read = binding_fixtures.UsbBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-usb-parent-arm-') as directory:
            output = Path(directory)
            (output / 'usb_abi.h').write_text(emit_usb_header(profile, read))
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                     '-fno-builtin', '-fno-stack-protector', '-fno-pic',
                     '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
                     '-I', str(SOURCE), '-I', str(output)]
            objects = []
            for name in NATIVE_SOURCES:
                target = output / (name + '.o')
                result = subprocess.run([compiler, *flags, '-c', str(SOURCE / name),
                    '-o', str(target)], capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stderr)
                objects.append(str(target))
            module = output / 'parent.o'
            subprocess.run([linker, '-r', *objects, '-o', str(module)], check=True,
                           capture_output=True, text=True, timeout=30)
            result = subprocess.run([nm, '--undefined-only', str(module)],
                check=True, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), '')
            result = subprocess.run([nm, '--defined-only', str(module)],
                check=True, capture_output=True, text=True, timeout=10)
            for name in ('start', 'poll', 'cleanup', 'report'):
                self.assertIn(' T ahv_usb_native_transport_' + name, result.stdout)


if __name__ == '__main__':
    unittest.main()
