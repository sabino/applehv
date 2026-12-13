"""Owned exact-build one-shot poll scheduling; synthetic refs, not hardware."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.usb_bindings import emit_usb_header
from tests import test_usb_bindings as binding_fixtures
from tests import test_usb_native_transport as transport_fixtures

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class UsbNativeTimerTests(unittest.TestCase):
    def test_guarded_context_cadence_and_dispatched_worker_retention(self):
        compiler = shutil.which('cc')
        self.assertTrue(compiler, 'Host C compiler is required')
        scenarios = ('identity', 'irq', 'interrupt-stack', 'context', 'loop',
                     'owner-method', 'factory-null', 'expansion-null', 'callout-null',
                     'timer-vtable', 'add-failure', 'add-applied-failure',
                     'first-arm-failure', 'cadence', 'waiting-worker', 'rearm-failure',
                     'poll-failure', 'parent-stopping', 'parent-uncertain',
                     'pending-descriptors', 'remove-failure', 'callback-context',
                     'wrong-callback-owner', 'gate-loss', 'timer-takeover',
                     'disabled-gate', 'disabled-source',
                     *(f'guard-{n}' for n in range(19)))
        with tempfile.TemporaryDirectory(prefix='applehv-usb-timer-') as directory:
            target = Path(directory) / 'test'
            result = subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra',
                '-Wpedantic', '-Werror', '-fsanitize=undefined',
                '-fno-sanitize-recover=all', '-DAHV_USB_TIMER_HOST_TEST',
                '-I', str(SOURCE), str(ROOT / 'tests/usb_native_timer_test.c'),
                str(SOURCE / 'native_timer.c'), '-o', str(target)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            for scenario in scenarios:
                with self.subTest(scenario=scenario):
                    result = subprocess.run([str(target), scenario],
                        capture_output=True, text=True, timeout=10)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_NATIVE_TIMER_PASS')

    def test_a53_timer_transport_publication_closure_has_no_imports(self):
        compiler, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(compiler and linker and nm, 'Native cross-build tools are required')
        profile, _, read = binding_fixtures.UsbBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-usb-timer-arm-') as directory:
            output = Path(directory)
            (output / 'usb_abi.h').write_text(emit_usb_header(profile, read))
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                     '-fno-builtin', '-fno-stack-protector', '-fno-pic',
                     '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
                     '-I', str(SOURCE), '-I', str(output)]
            objects = []
            for name in ('native_timer.c', *transport_fixtures.NATIVE_SOURCES):
                target = output / (name + '.o')
                result = subprocess.run([compiler, *flags, '-c', str(SOURCE / name),
                    '-o', str(target)], capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stderr)
                objects.append(str(target))
            module = output / 'timer-parent.o'
            subprocess.run([linker, '-r', *objects, '-o', str(module)], check=True,
                           capture_output=True, text=True, timeout=30)
            result = subprocess.run([nm, '--undefined-only', str(module)],
                check=True, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), '')
            result = subprocess.run([nm, '--defined-only', str(module)],
                check=True, capture_output=True, text=True, timeout=10)
            for name in ('start', 'cleanup', 'report'):
                self.assertIn(' T ahv_usb_native_timer_' + name, result.stdout)


if __name__ == '__main__':
    unittest.main()
