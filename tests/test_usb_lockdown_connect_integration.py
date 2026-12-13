"""Original connect policy integration fixtures; no physical acceptance."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

from applehv.usb_bindings import emit_usb_header
from tests import test_usb_bindings as binding_fixtures
from tests.test_usb_native_transport import NATIVE_SOURCES

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class UsbLockdownConnectIntegrationTests(unittest.TestCase):
    def test_actual_parent_pio_controller_transition_ownership(self):
        compiler = shutil.which('cc')
        self.assertTrue(compiler)
        scenarios = ('bad-frequency', 'held', 'first-listener', 'fallback',
                     'recycle', 'drain-failure', 'drain-lied', 'on-failure',
                     'write-failure', 'readback-failure', 'clock-backwards',
                     'invalid-listener', 'cable-absence', 'unknown-cable')
        with tempfile.TemporaryDirectory(prefix='ahv-usb-lockdown-integration-') as d:
            target = Path(d) / 'test'
            command = [compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                       '-Werror', '-fsanitize=address,undefined',
                       '-fno-sanitize-recover=all', '-DAHV_USB_TRANSPORT_HOST_TEST',
                       '-DAHV_USB_LOCKDOWN_CONNECT_GATE=1', '-I', str(SOURCE),
                       str(ROOT / 'tests/usb_lockdown_connect_integration_test.c'),
                       *[str(SOURCE / n) for n in ('native_transport.c', 'musb_pio.c',
                         'phy_serial.c', 'native_controller.c', 'transfers.c',
                         'lockdown_connect_gate.c')], '-o', str(target)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            for scenario in scenarios:
                with self.subTest(scenario=scenario):
                    result = subprocess.run([str(target), scenario], capture_output=True,
                                            text=True, timeout=10, env={**os.environ,
                                            'ASAN_OPTIONS': 'detect_leaks=0'})
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout.strip(),
                                     'SYNTHETIC_USB_LOCKDOWN_INTEGRATION_PASS')

    def test_gated_a53_closure_and_explicit_identity_opt_in(self):
        compiler, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(compiler and linker and nm)
        profile, _, read = binding_fixtures.UsbBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='ahv-usb-lockdown-arm-') as d:
            output = Path(d)
            (output / 'usb_abi.h').write_text(emit_usb_header(profile, read))
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                     '-fno-builtin', '-fno-stack-protector', '-fno-pic',
                     '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
                     '-I', str(SOURCE), '-I', str(output)]
            objects = []
            for name in (*NATIVE_SOURCES, 'lockdown_connect_gate.c'):
                target = output / (name + '.o')
                result = subprocess.run([compiler, *flags,
                    '-DAHV_USB_LOCKDOWN_CONNECT_GATE=1',
                    '-DAHV_USB_LOCKDOWN_LISTENER_OBSERVER_ENTRY=0xc08911d7u',
                    '-DAHV_USB_PINE64_IDENTITY=1', '-c', str(SOURCE / name),
                    '-o', str(target)], capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stderr)
                objects.append(str(target))
            module = output / 'module.o'
            result = subprocess.run([linker, '-r', *objects, '-o', str(module)],
                                    capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = subprocess.run([nm, '--undefined-only', str(module)],
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), '')
            candidate = (output / 'native_publication.c.o').read_bytes()
            self.assertIn(b'PINE64\0', candidate)
            self.assertIn(b'PinePhone v1.2a\0', candidate)
            self.assertNotIn(b'AppleHV Research\0', candidate)
            default = output / 'default-publication.o'
            subprocess.run([compiler, *flags, '-c', str(SOURCE / 'native_publication.c'),
                            '-o', str(default)], check=True, capture_output=True, timeout=30)
            ordinary = default.read_bytes()
            self.assertIn(b'AppleHV Research\0', ordinary)
            self.assertIn(b'PinePhone iOS\0', ordinary)
            self.assertNotIn(b'PINE64\0', ordinary)


if __name__ == '__main__':
    unittest.main()
