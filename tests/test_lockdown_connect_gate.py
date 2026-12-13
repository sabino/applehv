"""Real attachment policy with original synthetic observed-owner fixtures."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class LockdownConnectGateTests(unittest.TestCase):
    def test_actual_policy_owner_ack_deadline_and_lifetime(self):
        with tempfile.TemporaryDirectory(prefix='applehv-connect-gate-') as tmp:
            binary = Path(tmp) / 'fixture'
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=address,undefined',
                            '-fno-sanitize-recover=all', '-DAHV_USB_LOCKDOWN_CONNECT_GATE=1',
                            '-I', str(SOURCE), str(ROOT / 'tests/lockdown_connect_gate_test.c'),
                            str(SOURCE / 'lockdown_connect_gate.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True, timeout=30)
            for case in ('waiting', 'deadline', 'recycle', 'inherited', 'pending',
                         'admission', 'observation', 'operation', 'clock',
                         'lifetime', 'reset', 'guards'):
                with self.subTest(case=case):
                    run = subprocess.run([str(binary), case], capture_output=True,
                                         text=True, timeout=10,
                                         env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertEqual(run.stdout.strip(), 'SYNTHETIC_LOCKDOWN_CONNECT_GATE_PASS')

    def test_timed_reconnect_waits_for_real_off_and_caps_attempts(self):
        with tempfile.TemporaryDirectory(prefix='applehv-reconnect-') as tmp:
            for limit in (1,2):
                binary=Path(tmp)/str(limit)
                subprocess.run(['cc','-std=c17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-DAHV_USB_LOCKDOWN_CONNECT_GATE=1','-DAHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS=75',f'-DAHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT={limit}','-I',str(SOURCE),str(ROOT/'tests/lockdown_connect_gate_test.c'),str(SOURCE/'lockdown_connect_gate.c'),'-o',str(binary)],check=True,capture_output=True,text=True)
                run=subprocess.run([str(binary),'timed'],text=True,capture_output=True,timeout=10,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
                self.assertEqual(run.returncode,0,run.stderr)
                self.assertEqual(run.stdout.strip(),'SYNTHETIC_LOCKDOWN_CONNECT_GATE_PASS')

    def test_arm_closure_and_default_absent_zero_identity(self):
        compiler, nm = shutil.which('clang'), shutil.which('llvm-nm')
        self.assertTrue(compiler and nm, 'Native cross-build tools required')
        with tempfile.TemporaryDirectory(prefix='applehv-connect-gate-arm-') as tmp:
            directory = Path(tmp)
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                     '-fno-builtin', '-fno-stack-protector', '-fno-pic',
                     '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
                     '-I', str(SOURCE)]
            objects = {}
            for variant, define in (('absent', []), ('zero', ['-DAHV_USB_LOCKDOWN_CONNECT_GATE=0']),
                                    ('on', ['-DAHV_USB_LOCKDOWN_CONNECT_GATE=1'])):
                obj = directory / (variant + '.o')
                subprocess.run([compiler, *flags, *define, '-c',
                                str(SOURCE / 'lockdown_connect_gate.c'), '-o', str(obj)],
                               check=True, capture_output=True, text=True, timeout=30)
                objects[variant] = obj
                symbols = subprocess.run([nm, '--undefined-only', str(obj)],
                                         check=True, capture_output=True, text=True, timeout=10)
                self.assertEqual(symbols.stdout.strip(), '')
            self.assertEqual(objects['absent'].read_bytes(), objects['zero'].read_bytes())
            defined = subprocess.run([nm, '--defined-only', str(objects['on'])],
                                     check=True, capture_output=True, text=True, timeout=10)
            for function in ('init', 'step', 'complete', 'cancel'):
                self.assertIn(' T ahv_lockdown_connect_gate_' + function, defined.stdout)
            for variant in ('absent', 'zero'):
                symbols = subprocess.run([nm, '--defined-only', str(objects[variant])],
                                         check=True, capture_output=True, text=True, timeout=10)
                self.assertEqual(symbols.stdout.strip(), '')


if __name__ == '__main__':
    unittest.main()
