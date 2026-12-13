"""Safety-net-before-VFS composition and honest failure behavior."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class DiagnosticSessionTests(unittest.TestCase):
    def test_independent_recovery_precedes_reads_and_dump(self):
        self.run_fixture(False)

    def test_receive_freeze_and_dump_remain_inside_recovery_lease(self):
        self.run_fixture(True)

    def run_fixture(self,extended):
        with tempfile.TemporaryDirectory(prefix='applehv-diagnostic-session-') as tmp:
            binary = Path(tmp) / 'fixture'
            subprocess.run(['cc', *(['-DAHV_USB_RECEIVE_CAPTURE=1'] if extended else []), '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-I', str(SOURCE), str(ROOT / 'tests/diagnostic_session_test.c'),
                            str(SOURCE / 'diagnostic_session.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            for case in ('normal', 'admission-error', 'not-armed', 'not-inhibited',
                         'release-busy', 'bootstrap-release-busy', 'log-error'):
                with self.subTest(case=case):
                    result = subprocess.run([str(binary), case], timeout=15, text=True,
                                            capture_output=True,
                                            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout.strip(), 'SYNTHETIC_DIAGNOSTIC_SESSION_PASS')
