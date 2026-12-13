"""Synthetic mapping and immutable watchdog deadline boundary checks."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-input/watchdog_deadline.c'

HARNESS = r'''
#include "watchdog_deadline.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static _Alignas(4096) uint32_t page[1024];
static unsigned maps, devices;
static int failure;

static uintptr_t map_io(uintptr_t physical, uintptr_t bytes)
{
    maps++;
    assert(physical == 0x01c20000 && bytes == 0x1000);
    if (failure == 1) return 0;
    if (failure == 2) return (uintptr_t)page + 4;
    return (uintptr_t)page;
}

static uintptr_t map_device(uintptr_t va, uintptr_t pa, uintptr_t end,
                            uint32_t flags)
{
    devices++;
    assert(va == (uintptr_t)page && pa == 0x01c20000 &&
           end == 0x01c21000 && flags == 3);
    return failure == 3 ? va : va + 0x1000;
}

static AhvWatchdogDeadline fresh(void)
{
    AhvWatchdogDeadline state = {0};
    memset(page, 0, sizeof(page));
    page[0xcb0 / 4] = 0xdeadbeef;
    page[0xcb4 / 4] = 1;
    page[0xcb8 / 4] = 0xb1;
    maps = devices = 0;
    failure = 0;
    return state;
}

int main(void)
{
    AhvWatchdogDeadline s = fresh(), saved;
    uint64_t start = UINT64_C(0xfffffff0);
    assert(ahv_watchdog_deadline_init(&s, start, 24000000, map_io, map_device));
    assert(maps == 1 && devices == 1 && s.page == &page[0xc00 / 4]);
    assert(s.cutoff == start + UINT64_C(3936000000));
    assert(s.cutoff > UINT32_MAX);
    assert(ahv_watchdog_deadline_allows(&s, start, 24000000, 0));
    assert(ahv_watchdog_deadline_allows(&s, s.cutoff - 1, 24000000, 1));
    assert(!ahv_watchdog_deadline_allows(&s, s.cutoff, 24000000, 1));
    assert(!ahv_watchdog_deadline_allows(&s, s.cutoff + 1, 24000000, 1));
    assert(!ahv_watchdog_deadline_allows(&s, start - 1, 24000000, 1));
    assert(!ahv_watchdog_deadline_allows(&s, start, 24000000, 2));
    assert(!ahv_watchdog_deadline_allows(&s, start, 12000000, 0));
    saved = s;
    assert(!ahv_watchdog_deadline_init(&s, start + 100, 24000000,
                                     map_io, map_device));
    assert(memcmp(&s, &saved, sizeof(s)) == 0 && maps == 1 && devices == 1);
    page[0xcb4 / 4] = 0;
    assert(!ahv_watchdog_deadline_allows(&s, start, 24000000, 0));
    page[0xcb4 / 4] = 1;
    page[0xcb8 / 4] = 1;
    assert(!ahv_watchdog_deadline_allows(&s, start, 24000000, 0));
    page[0xcb8 / 4] = 0xb1;
    s.cutoff++;
    assert(!ahv_watchdog_deadline_allows(&s, start, 24000000, 0));
    s = saved;
    s.ready = 2;
    assert(!ahv_watchdog_deadline_allows(&s, start, 24000000, 0));
    s = saved;
    s.page = 0;
    assert(!ahv_watchdog_deadline_allows(&s, start, 24000000, 0));
    assert(page[0xcb0 / 4] == 0xdeadbeef); /* The guard never pets. */

    for (int cause = 1; cause <= 5; cause++) {
        s = fresh();
        failure = cause;
        if (cause == 4) page[0xcb4 / 4] = 0;
        if (cause == 5) page[0xcb8 / 4] = 1;
        assert(!ahv_watchdog_deadline_init(&s, start, 24000000,
                                         map_io, map_device));
        assert(s.attempted == 1 && s.ready == 0 && s.page == 0);
        assert(!ahv_watchdog_deadline_allows(&s, start, 24000000, 0));
        saved = s;
        failure = 0;
        assert(!ahv_watchdog_deadline_init(&s, start + 100, 24000000,
                                         map_io, map_device));
        assert(memcmp(&s, &saved, sizeof(s)) == 0);
        assert(page[0xcb0 / 4] == 0xdeadbeef);
    }
    s = fresh();
    assert(!ahv_watchdog_deadline_init(&s, start, 0, map_io, map_device));
    assert(maps == 0 && devices == 0);
    s = fresh();
    assert(!ahv_watchdog_deadline_init(&s, UINT64_MAX, 24000000,
                                     map_io, map_device));
    assert(maps == 0 && devices == 0);
    s = fresh();
    assert(ahv_watchdog_deadline_init(&s,
        UINT64_MAX - AHV_WDOG_CUTOFF_TICKS, 24000000, map_io, map_device));
    assert(s.cutoff == UINT64_MAX);
    assert(ahv_watchdog_deadline_allows(&s, UINT64_MAX - 1, 24000000, 0));
    assert(!ahv_watchdog_deadline_allows(&s, UINT64_MAX, 24000000, 0));
    s = fresh();
    assert(!ahv_watchdog_deadline_init(&s, start, 24000000, 0, map_device));
    assert(maps == 0 && devices == 0);
    assert(!ahv_watchdog_deadline_allows(0, start, 24000000, 0));
    return 0;
}
'''


class WatchdogDeadlineTest(unittest.TestCase):
    def test_mapping_failure_shutdown_and_immutable_64bit_cutoff(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('A host C compiler is unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            harness = directory / 'watchdog-test.c'
            executable = directory / 'watchdog-test'
            harness.write_text(HARNESS)
            subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-pedantic', '-I', str(SOURCE.parent), str(SOURCE),
                            str(harness), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    unittest.main()
