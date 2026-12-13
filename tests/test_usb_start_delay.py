"""Original delayed trial admission: real wrapper code with synthetic entries."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'
ARM_FLAGS = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-fno-unwind-tables',
             '-Os', '-Wall', '-Wextra', '-Werror']


class UsbStartDelayTests(unittest.TestCase):
    def test_actual_wrapper_wait_start_cancel_counter_and_terminal_paths(self):
        scenarios = ['normal', 'invalid', 'cancel', 'cancel-admission', 'cancel-wait-log',
                     'cancel-start-log', 'cancel-start-call', 'cancel-poll-counter',
                     'initial-frequency', 'changed-frequency', 'backwards-origin',
                     'backwards-last', 'full-wrap', 'low-word-wrap', 'deadline',
                     'past-deadline', 'late-start', 'start-edge-rollback',
                     'start-edge-frequency', 'start-error']
        with tempfile.TemporaryDirectory(prefix='applehv-usb-start-delay-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n'
                                           'void ahv_test_diagnostic_poll(void);\n')
            for configuration in ('normal', 'timer', 'timer-quiet', 'timer-quiet-active160'):
                flags = [] if configuration == 'normal' else ['-DAHV_USB_TRIAL_NATIVE_TIMER=1']
                if configuration.startswith('timer-quiet'):
                    flags += ['-DAHV_USB_TRIAL_QUIET=1']
                if configuration == 'timer-quiet-active160':
                    flags += ['-DAHV_USB_TRIAL_ACTIVE_SECONDS=160', '-DAHV_TEST_DIAGNOSTIC_GLUE=1',
                              '-DAHV_USB_KERNEL_DIAGNOSTIC_POLL=ahv_test_diagnostic_poll']
                binary = root / configuration
                subprocess.run([shutil.which('cc'), '-std=c17', '-Wall', '-Wextra',
                                '-Wpedantic', '-Werror', '-fsanitize=address,undefined',
                                '-fno-sanitize-recover=all', '-DAHV_USB_TRIAL_START_DELAY_SECONDS=30',
                                '-DAHV_USB_TRANSPORT_TRIAL_HOST_TEST=1', *flags,
                                '-I', str(root), '-I', str(SOURCE),
                                str(ROOT / 'tests/usb_start_delay_test.c'),
                                str(SOURCE / 'native_transport_trial.c'), '-o', str(binary)],
                               check=True, capture_output=True, text=True)
                for scenario in scenarios + ([] if configuration == 'normal' else ['timer-error']):
                    with self.subTest(configuration=configuration, scenario=scenario):
                        run = subprocess.run([str(binary), scenario], capture_output=True, text=True,
                                             timeout=10, env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
                        self.assertEqual(run.returncode, 0, run.stderr)
                        self.assertEqual(run.stdout.strip(), 'SYNTHETIC_USB_START_DELAY_PASS')

    def test_arm_zero_is_default_and_opt_in_uses_closed_atomics(self):
        clang = shutil.which('clang')
        self.assertIsNotNone(clang)
        with tempfile.TemporaryDirectory(prefix='applehv-usb-start-delay-arm-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n')
            for configuration in ('normal', 'timer-quiet', 'trace-timer-quiet'):
                flags = [] if configuration == 'normal' else ['-DAHV_USB_TRIAL_NATIVE_TIMER=1',
                                                             '-DAHV_USB_TRIAL_QUIET=1']
                if configuration == 'trace-timer-quiet':
                    flags += ['-DAHV_USB_EP0_TRACE=1']
                objects = []
                for seconds in (None, 0, 30):
                    output = root / f'{configuration}-{seconds}.o'
                    defines = [] if seconds is None else [f'-DAHV_USB_TRIAL_START_DELAY_SECONDS={seconds}']
                    subprocess.run([clang, *ARM_FLAGS, *flags, *defines, '-I', str(root),
                                    '-I', str(SOURCE), '-c', str(SOURCE / 'native_transport_trial.c'),
                                    '-o', str(output)], check=True, capture_output=True, text=True)
                    objects.append(output)
                self.assertEqual(objects[0].read_bytes(), objects[1].read_bytes())
                self.assertNotEqual(objects[0].read_bytes(), objects[2].read_bytes())
                undefined = subprocess.check_output(['llvm-nm', '-u', str(objects[2])], text=True)
                self.assertNotIn('__atomic', undefined)
                self.assertNotIn('__sync', undefined)
                instructions = subprocess.check_output(['llvm-objdump', '-d', str(objects[2])], text=True)
                self.assertRegex(instructions, r'\b(?:ldrex|ldaex)\b')
                self.assertRegex(instructions, r'\b(?:strex|stlex)\b')
                self.assertIn('mrrc', instructions)  # Architectural64-bit CNTVCT.

    def test_wait_configuration_is_bounded_below_wait_deadline(self):
        with tempfile.TemporaryDirectory(prefix='applehv-usb-start-delay-bound-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n')
            for seconds, valid in ((-1, False), (0, True), (30, True), (79, True), (80, False)):
                output = root / f'{seconds}.o'
                result = subprocess.run(['clang', *ARM_FLAGS,
                                         f'-DAHV_USB_TRIAL_START_DELAY_SECONDS={seconds}',
                                         '-I', str(root), '-I', str(SOURCE), '-c',
                                         str(SOURCE / 'native_transport_trial.c'), '-o', str(output)],
                                        capture_output=True, text=True)
                self.assertEqual(result.returncode == 0, valid, result.stderr)
                if not valid:
                    self.assertIn('0 through 79 measured seconds', result.stderr)

    def test_active_window_range_and_default80_are_exact(self):
        with tempfile.TemporaryDirectory(prefix='applehv-usb-active-bound-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n')
            for seconds, valid in ((None, True), (-1, False), (0, False), (1, True),
                                   (80, True), (160, True), (300, True), (301, False)):
                output = root / f'{seconds}.o'
                defines = [] if seconds is None else [f'-DAHV_USB_TRIAL_ACTIVE_SECONDS={seconds}']
                result = subprocess.run(['clang', *ARM_FLAGS, *defines,
                    '-DAHV_USB_TRIAL_START_DELAY_SECONDS=30', '-DAHV_USB_TRIAL_NATIVE_TIMER=1',
                    '-DAHV_USB_TRIAL_QUIET=1', '-DAHV_USB_EP0_TRACE=1',
                    '-I', str(root), '-I', str(SOURCE), '-c',
                    str(SOURCE / 'native_transport_trial.c'), '-o', str(output)],
                    capture_output=True, text=True)
                self.assertEqual(result.returncode == 0, valid, result.stderr)
                if not valid:
                    self.assertIn('1 through 300 measured seconds', result.stderr)
            self.assertEqual((root / 'None.o').read_bytes(), (root / '80.o').read_bytes())

    def test_reconnect_only_extended_window_remains_bounded(self):
        with tempfile.TemporaryDirectory(prefix='applehv-usb-reconnect-bound-') as tmp:
            root=Path(tmp)
            (root/'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "'+'a'*40+'"\n')
            for seconds,valid in ((420,True),(480,True),(481,False),(0,False)):
                result=subprocess.run(['clang',*ARM_FLAGS,f'-DAHV_USB_TRIAL_ACTIVE_SECONDS={seconds}','-DAHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS=75','-I',str(root),'-I',str(SOURCE),'-c',str(SOURCE/'native_transport_trial.c'),'-o',str(root/f'{seconds}.o')],text=True,capture_output=True)
                self.assertEqual(result.returncode==0,valid,result.stderr)
                if not valid:self.assertIn('1 through 480 measured seconds',result.stderr)
