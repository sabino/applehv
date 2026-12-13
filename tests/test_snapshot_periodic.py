"""Bounded timed census: real implementation, original synthetic kernel APIs."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest
from test_native_snapshot import HEADER

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class PeriodicSnapshotTests(unittest.TestCase):
    def test_cadence_freeze_errors_limits_and_reference_balance(self):
        self.run_fixture(False)

    def test_receive_observer_extended_census_and_frame_cap(self):
        self.run_fixture(True)

    def run_fixture(self,extended):
        with tempfile.TemporaryDirectory(prefix='applehv-periodic-') as tmp:
            directory = Path(tmp)
            (directory / 'snapshot_abi.h').write_text(HEADER)
            if extended:
                (directory / 'receive_abi.h').write_text('int fake_option(void *,int,int *,int *);\n#define AHV_RECEIVE_OPTION fake_option\n')
                (directory / 'extension.c').write_text('#include "native_thread_capture.h"\nvoid ahv_usb_thread_sample(void *p,AhvPeriodicThread *r){(void)p;r->result=-1;}\nint fake_option(void *s,int o,int *v,int *n){(void)s;(void)o;*v=1234;*n=4;return 0;}\n')
            binary = directory / 'fixture'
            subprocess.run(['cc', *(['-DAHV_USB_RECEIVE_CAPTURE=1','-DAHV_PERIODIC_CAPACITY=44','-DAHV_PERIODIC_FRAME_PRINT_CAP=1',str(directory/'extension.c')] if extended else []), '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-I', str(directory), '-I', str(SOURCE),
                            str(ROOT / 'tests/snapshot_periodic_test.c'),
                            str(SOURCE / 'native_snapshot.c'),
                            str(SOURCE / 'snapshot_periodic.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            for scenario in ('normal', 'absent', 'api-errors', 'overflow',
                             'history-busy', 'interface-errors', 'freeze',
                             'rollback', 'late', 'change', 'commcenter'):
                with self.subTest(scenario=scenario):
                    result = subprocess.run([str(binary), scenario], timeout=15,
                                            capture_output=True, text=True,
                                            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout.strip(), 'SYNTHETIC_PERIODIC_SNAPSHOT_PASS')
