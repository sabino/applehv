"""Actual bounded connect observer with synthetic kernel references and APIs."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'
HEADER = r'''
#include <stdint.h>
void *fake_find(unsigned); void fake_release(void *);
unsigned fake_pid(void *); unsigned fake_version(void *); unsigned fake_exiting(void *);
const char *fake_name(void *);
int fake_fp(void *,unsigned,void **,void **); int fake_drop(void *,unsigned,void *);
int fake_type(void *,int *,int *,int *); int fake_sock_name(void *,void *,unsigned);
int fake_listen(void *,int *,int *);
int fake_if(const char *,void **); unsigned fake_flags(void *);
int fake_list(void *,void ***); int fake_address(void *,void *,unsigned);
void fake_free(void **); int fake_if_release(void *);
uint64_t fake_tick(void); int fake_connect(void *,const uint8_t *,int);
#define AHV_SNAPSHOT_FIND_PID fake_find
#define AHV_SNAPSHOT_RELEASE_PID fake_release
#define AHV_SNAPSHOT_PID fake_pid
#define AHV_SNAPSHOT_VERSION fake_version
#define AHV_SNAPSHOT_EXITING fake_exiting
#define AHV_SNAPSHOT_NAME fake_name
#define AHV_SNAPSHOT_FP_SOCKET fake_fp
#define AHV_SNAPSHOT_FP_DROP fake_drop
#define AHV_SNAPSHOT_SOCK_TYPE fake_type
#define AHV_SNAPSHOT_SOCK_NAME fake_sock_name
#define AHV_SNAPSHOT_SOCK_LISTEN fake_listen
#define AHV_SNAPSHOT_FIND_IF fake_if
#define AHV_SNAPSHOT_IF_FLAGS fake_flags
#define AHV_SNAPSHOT_IF_LIST fake_list
#define AHV_SNAPSHOT_ADDR_COPY fake_address
#define AHV_SNAPSHOT_FREE_ADDR_LIST fake_free
#define AHV_SNAPSHOT_RELEASE_IF fake_if_release
#define AHV_SNAPSHOT_TICK fake_tick
#define AHV_SNAPSHOT_REAL_CONNECT fake_connect
'''


class NativeSnapshotTests(unittest.TestCase):
    def test_actual_observer_balances_references_and_reports_limits_and_errors(self):
        self.assertIsNotNone(shutil.which('cc'))
        with tempfile.TemporaryDirectory(prefix='applehv-kernel-snapshot-') as tmp:
            directory = Path(tmp)
            (directory / 'snapshot_abi.h').write_text(HEADER)
            binary = directory / 'fixture'
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-I', str(directory), '-I', str(SOURCE),
                            str(ROOT / 'tests/native_snapshot_test.c'),
                            str(SOURCE / 'native_snapshot.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            for scenario in ('normal', 'absent', 'api-errors', 'overflow',
                             'unselected', 'history-busy', 'interface-errors'):
                with self.subTest(scenario=scenario):
                    result = subprocess.run([str(binary), scenario], timeout=15,
                                            capture_output=True, text=True,
                                            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout.strip(), 'SYNTHETIC_KERNEL_SNAPSHOT_PASS')
