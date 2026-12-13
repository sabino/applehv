"""Opt-in real-timer wrapper admission/lifetime fixtures, not hardware."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.usb_bindings import emit_usb_header
from tests import test_usb_bindings as bindings
from tests import test_usb_native_transport as transport

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class UsbTransportTrialTests(unittest.TestCase):
    def test_supervisor_timer_start_failure_and_retained_cleanup(self):
        cc = shutil.which('cc')
        self.assertTrue(cc, 'Host C compiler is required')
        with tempfile.TemporaryDirectory(prefix='applehv-usb-timer-trial-') as tmp:
            output = Path(tmp)
            (output / 'trial_abi.h').write_text(
                '#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + '0' * 40 + '"\n')
            for enabled in (False, True):
                target = output / ('timer' if enabled else 'parent')
                subprocess.run([cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                    '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                    '-DAHV_USB_TRANSPORT_TRIAL_HOST_TEST',
                    *(['-DAHV_USB_TRIAL_NATIVE_TIMER=1'] if enabled else []),
                    '-I', str(SOURCE), '-I', str(output),
                    str(ROOT / 'tests/usb_transport_trial_test.c'),
                    str(SOURCE / 'native_transport_trial.c'), '-o', str(target)],
                    check=True, capture_output=True, text=True, timeout=30)
                scenarios = ('happy', 'frequency', 'transport-failure')
                if enabled:
                    scenarios += ('timer-failure', 'bad-postcondition', 'gate-failure',
                                  'callback-failure', 'cleanup-failure', 'source-live')
                for scenario in scenarios:
                    with self.subTest(timer=enabled, scenario=scenario):
                        result = subprocess.run([str(target), scenario], check=True,
                            capture_output=True, text=True, timeout=10)
                        self.assertEqual(result.stdout.strip(), 'SYNTHETIC_USB_TRANSPORT_TRIAL_PASS')

    def test_opt_in_a53_trial_timer_parent_closure_has_no_imports(self):
        compiler, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(compiler and linker and nm, 'Native cross-build tools are required')
        profile, _, read = bindings.UsbBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-usb-timer-trial-arm-') as tmp:
            output = Path(tmp)
            (output / 'usb_abi.h').write_text(emit_usb_header(profile, read))
            (output / 'trial_abi.h').write_text(
                '#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + '0' * 40 + '"\n')
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                     '-fno-builtin', '-fno-stack-protector', '-fno-pic',
                     '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
                     '-I', str(SOURCE), '-I', str(output)]
            objects = []
            for name in ('native_transport_trial.c', 'native_timer.c', *transport.NATIVE_SOURCES):
                target = output / (name + '.o')
                result = subprocess.run([compiler, *flags,
                    *(['-DAHV_USB_TRIAL_NATIVE_TIMER=1'] if name == 'native_transport_trial.c' else []),
                    '-c', str(SOURCE / name), '-o', str(target)],
                    capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stderr)
                objects.append(str(target))
            module = output / 'timer-trial.o'
            subprocess.run([linker, '-r', *objects, '-o', str(module)],
                           check=True, capture_output=True, text=True, timeout=30)
            result = subprocess.run([nm, '--undefined-only', str(module)],
                check=True, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), '')


if __name__ == '__main__':
    unittest.main()
