"""Shared queue/transfer coverage with each exact-build emitted storage layout.

This is a host component test using synthetic payloads. Native worker sleep,
reentrant overflow allocation, Apple code and physical I/O are outside its scope.
"""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.kernel_entry import CONTRACTS
from applehv.native_bindings import emit_storage_layout, select_bindings

ROOT = Path(__file__).resolve().parents[1]


class StorageLayoutQueueTest(unittest.TestCase):
    def test_both_layouts_keep_64k_transfers_across_full_queue_retry(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('Host C compiler unavailable')
        storage = ROOT / 'platform/native/pinephone-xnu-storage'
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            generated = directory / 'layouts.c'
            generated.write_text(''.join(
                emit_storage_layout(
                    select_bindings(CONTRACTS[build].kernel_sha256), name)
                for build, name in [('4A102', 'fixture_4a102'),
                                    ('7E18', 'fixture_7e18')]))
            executable = directory / 'storage-layout-queue'
            subprocess.run(
                [compiler, '-std=c17', '-O2', '-Wall', '-Wextra', '-Werror',
                 '-I', str(storage), str(storage / 'layout.c'),
                 str(storage / 'transfer.c'),
                 str(ROOT / 'tests/storage_layout_queue_test.c'), str(generated),
                 '-o', str(executable)],
                check=True, capture_output=True)
            result = subprocess.run([str(executable)], check=True,
                                    capture_output=True, text=True, timeout=30)
            for build in ('4A102', '7E18'):
                with self.subTest(build=build):
                    self.assertIn(
                        f'{build}: 64 KiB reads/writes, full queue rejection/retry, '
                        'FIFO, one completion: PASS', result.stdout)


if __name__ == '__main__':
    unittest.main()
