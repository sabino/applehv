"""Optional sampler callback observes copied query context outside publication."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest
from test_process_observer import HOST_ABI, GUARD_HOST_ABI

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'


class ObserverThreadHookTests(unittest.TestCase):
    def test_callback_preserves_stock_and_activation_forwarding(self):
        with tempfile.TemporaryDirectory(prefix='applehv-observer-hook-') as tmp:
            directory = Path(tmp)
            (directory / 'observer_abi.h').write_text(HOST_ABI + GUARD_HOST_ABI + '''
#define AHV_OBSERVER_ACTIVATION_CALLER_GUARD 1
#define AHV_OBSERVER_START_FLAGS 0u
void synthetic_query_hook(const AhvProcessObserverQuery *,void *);
#define AHV_OBSERVER_DIAGNOSTIC_QUERY(q,t) synthetic_query_hook(q,t)
''')
            fixture = directory / 'fixture.c'
            fixture.write_text('''
#include "process_observer.h"
#define main observer_fixture_main
#include "process_observer_test.c"
#undef main
static unsigned callback_count;
void synthetic_query_hook(const AhvProcessObserverQuery *q,void *thread) {
    assert(q && thread==fake_thread());
    AhvProcessObserverSnapshot lifecycle;
    AhvProcessObserverQuerySnapshot queries;
    assert(ahv_observer_snapshot(&lifecycle)==0);
    assert(ahv_observer_query_snapshot(&queries)==0);
    assert(queries.count==0 && !q->sequence && !q->result);
    ++callback_count;
}
int main(int argc,char **argv) {
    int result=observer_fixture_main(argc,argv);
    assert(callback_count==(!strcmp(argv[1],"guard-names")?0u:1u));
    return result;
}
''')
            binary = directory / 'fixture'
            subprocess.run(['clang', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-DAHV_PROCESS_OBSERVER_TEST=1', '-I', str(directory),
                            '-I', str(SOURCE), '-I', str(ROOT / 'tests'),
                            str(SOURCE / 'process_observer.c'), str(fixture), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            for case in ('guard-positive', 'guard-product', 'guard-pc', 'guard-names'):
                with self.subTest(case=case):
                    result = subprocess.run([str(binary), case], capture_output=True,
                                            text=True, timeout=15,
                                            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
                    self.assertEqual(result.returncode, 0, result.stderr)
