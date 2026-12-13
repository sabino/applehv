"""Bounded original kernel log reader with synthetic VFS ownership and errors."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'
HEADER = r'''
#include <stdint.h>
#include "native_log_capture.h"
int fake_safe_context(void); void *fake_context(void);
void *fake_credential(void *); void *fake_process(void *);
int fake_lookup(const char *,int,void **,void *); int fake_vtype(void *);
int64_t fake_size(void *);
int fake_read(void *,void *,int,int64_t,void *,int32_t *,void *);
int fake_put(void *); uint64_t fake_tick(void); void fake_microtime(AhvLogTimeval *);
#define AHV_LOG_SAFE_CONTEXT fake_safe_context
#define AHV_LOG_CURRENT_CONTEXT fake_context
#define AHV_LOG_CONTEXT_CREDENTIAL fake_credential
#define AHV_LOG_CONTEXT_PROCESS fake_process
#define AHV_LOG_LOOKUP fake_lookup
#define AHV_LOG_VTYPE fake_vtype
#define AHV_LOG_FILE_SIZE fake_size
#define AHV_LOG_READ fake_read
#define AHV_LOG_PUT fake_put
#define AHV_LOG_TICK fake_tick
#define AHV_LOG_MICROTIME fake_microtime
'''


class NativeLogCaptureTests(unittest.TestCase):
    def test_actual_reader_balances_refs_rejects_unsafe_context_and_bounds_partial_evidence(self):
        self.assertIsNotNone(shutil.which('cc'))
        with tempfile.TemporaryDirectory(prefix='applehv-log-capture-') as tmp:
            directory = Path(tmp)
            (directory / 'log_abi.h').write_text(HEADER)
            binary = directory / 'fixture'
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-I', str(directory), '-I', str(SOURCE),
                            str(ROOT / 'tests/native_log_capture_test.c'),
                            str(SOURCE / 'native_log_capture.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            scenarios = ('normal', 'tail', 'medium', 'exact', 'empty', 'zero-inconsistent',
                         'missing-recovery', 'missing-worker', 'unsafe-context',
                         'null-context', 'null-credential', 'null-process',
                         'lookup-error', 'lookup-null', 'nonregular', 'huge',
                         'negative-size', 'read-error', 'tail-error', 'bad-resid-negative',
                         'bad-resid-large', 'growth', 'shrink', 'put-error',
                         'bad-calendar', 'after-huge', 'recursive', 'early-dump')
            for scenario in scenarios:
                with self.subTest(scenario=scenario):
                    result = subprocess.run([str(binary), scenario], timeout=15,
                                            capture_output=True, text=True,
                                            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertTrue(result.stdout.endswith('SYNTHETIC_NATIVE_LOG_CAPTURE_PASS\n'))
                    # Reassemble serialized bytes, independently verify length,
                    # contiguous windows, content, FNV and the fixed total cap.
                    total = 0
                    for match in re.finditer(r'^AHV_USB_LOG_WINDOW index=(\d+) offset=([0-9a-f]+)/([0-9a-f]+).*?requested=(\d+).*?bytes=(\d+) fnv1a=([0-9a-f]+)$', result.stdout, re.M):
                        window, hi, lo, requested, count, digest = match.groups()
                        offset = (int(hi, 16) << 32) | int(lo, 16)
                        data = bytearray()
                        for row in re.finditer(rf'^AHV_USB_LOG_DATA window={window} start=(\d+) bytes=(\d+) hex=([0-9a-f]+)$', result.stdout, re.M):
                            start, length, encoded = row.groups()
                            self.assertEqual(int(start), len(data))
                            part = bytes.fromhex(encoded)
                            self.assertEqual(len(part), int(length))
                            self.assertLessEqual(len(part), 128)
                            data.extend(part)
                        self.assertEqual(len(data), int(count))
                        self.assertLessEqual(len(data), 4096)
                        self.assertEqual(data, bytes(((offset+i)*17+3) & 255 for i in range(len(data))))
                        fnv = 2166136261
                        for value in data:
                            fnv = ((fnv ^ value) * 16777619) & 0xffffffff
                        self.assertEqual(int(digest, 16), fnv if int(requested) else 0)
                        total += len(data)
                    self.assertLessEqual(total, 8192)
