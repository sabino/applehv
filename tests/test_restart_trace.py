"""Original synthetic guards and actual wrapper ABI behavior."""
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
import zlib

from applehv import restart_trace as t
from scripts.build_pinephone_xnu_timed_reboot import thumb_bl


class RestartTraceTests(unittest.TestCase):
    def test_normal_final_reset_maps_without_arming_and_clears_only_recovery_after_drain(self):
        with tempfile.TemporaryDirectory() as directory:
            d=Path(directory)
            (d/'restart_abi.h').write_text('''
#define AHV_RESTART_CURRENT_THREAD fixture_thread
#define AHV_RESTART_LOG logger
#define AHV_RESTART_DELAY delay
#define AHV_RESTART_BOOT boot
#define AHV_RESTART_WRAPPERS
#define AHV_RESTART_NATIVE_TRACE 1
#define AHV_RESTART_NORMAL_SELECTOR 1
#define AHV_RESTART_NATIVE_STORAGE_DRAIN drain
#define AHV_RESTART_NATIVE_HVC_RESET reset
#define AHV_RESTART_NATIVE_STATE ((uintptr_t)fixture_state)
#define AHV_RESTART_MAP_IO mapper
#define AHV_RESTART_MAP_DEVICE device
''')
            (d/'fixture.c').write_text('''
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static uintptr_t timer,rtc;static uint32_t fixture_state[80];
static unsigned drains,resets,arms;static int rtc_fail,arm_fail;static uint32_t drain_result;
static uint32_t fixture_thread(void) {return 123;}
static void logger(const char *f,...) {(void)f;}
static uint32_t delay(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 (void)a;(void)b;(void)c;(void)d;return 0;
}
static void boot(uint32_t a,uint32_t b,uint32_t c) {(void)a;(void)b;(void)c;}
static uint32_t drain(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 assert(a==5 && b==6 && c==7 && d==8);++drains;return drain_result;
}
static uintptr_t mapper(uintptr_t p,uint32_t n) {
 assert(n==4096);return p==0x01c20000?timer:rtc_fail?0:rtc;
}
static uintptr_t device(uintptr_t v,uintptr_t p,uintptr_t e,uint32_t f) {
 assert((p==0x01c20000 || p==0x01f00000) && e==p+4096 && f==3);return v+4096;
}
static uint32_t reset(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 assert(a==(uint32_t)(timer+0xc00) && !b && !c && !d);
 assert(*(uint32_t *)(rtc+0x100)!=0x5ab946a5u);++resets;return 0;
}
static int fixture_arm(uintptr_t base) {
 assert(base==timer+0xc00 && drains && !drain_result);++arms;return arm_fail;
}
#define ahv_a64_reset_watchdog_arm fixture_arm
#define AHV_RESTART_HOST_TEST 1
#define AHV_RESTART_KERNEL_BOOT_REPRO 1
#include "''' + str(t.SOURCE) + '''"
int main(void) {
 timer=(uintptr_t)aligned_alloc(4096,4096);rtc=(uintptr_t)aligned_alloc(4096,4096);
 assert(timer && rtc);memset((void *)timer,0xa5,4096);memset((void *)rtc,0x5a,4096);
 rtc_fail=1;assert(ahv_restart_prepare_watchdog()==-3);rtc_fail=0;
 assert(!ahv_restart_prepare_watchdog() && !arms && !resets && !drains);
 for(unsigned i=0;i<4096;++i)assert(((uint8_t *)timer)[i]==0xa5 && ((uint8_t *)rtc)[i]==0x5a);
 *(uint32_t *)(rtc+0x100)=0x5ab946a5u;
 ahv_restart_native_request(42,0);assert(!arms && !resets);
 drain_result=9;assert(ahv_restart_native_drain(5,6,7,8)==9);
 ahv_restart_native_request(42,0);assert(!arms && !resets && *(uint32_t *)(rtc+0x100)==0x5ab946a5u);
 drain_result=0;assert(!ahv_restart_native_drain(5,6,7,8));
 arm_fail=-1;ahv_restart_native_request(42,0);assert(arms==1 && !resets && *(uint32_t *)(rtc+0x100)==0x5ab946a5u);
 arm_fail=0;ahv_restart_native_request(42,0);assert(arms==2 && resets==1 && !*(uint32_t *)(rtc+0x100));
 *(uint32_t *)(rtc+0x100)=0x5aad52a5u;
 ahv_restart_native_request(42,0);assert(arms==3 && resets==2 && *(uint32_t *)(rtc+0x100)==0x5aad52a5u);
 for(unsigned i=0;i<4096;++i)if(i<0x100 || i>=0x104)assert(((uint8_t *)rtc)[i]==0x5a);
 free((void *)timer);free((void *)rtc);return 0;
}
''')
            compiled=subprocess.run(['clang','-std=c17','-Wall','-Wextra','-Werror','-I',str(d),
                            str(d/'fixture.c'),'-o',str(d/'fixture')],capture_output=True,text=True)
            self.assertEqual(compiled.returncode,0,compiled.stderr)
            subprocess.run([str(d/'fixture')],check=True,capture_output=True)

    def test_mapping_callables_retain_proven_native_instruction_state(self):
        symbols = json.loads(t.TABLE.read_text())['symbols']
        t.guard_mapping_bindings(symbols)
        for name in ('map_io', 'map_device'):
            changed = [dict(s, target=s['target'] & ~1) if s['name'] == name else s
                       for s in symbols]
            with self.assertRaisesRegex(ValueError, 'callable differs: ' + name):
                t.guard_mapping_bindings(changed)

    def test_all_calls_guarded_before_any_change(self):
        prefix = bytes(range(16))
        symbols = [dict(name='fixture', target=0xc0000041,
                        prefix_sha256=hashlib.sha256(prefix).hexdigest(),
                        sites=[0xc0000010, 0xc0000020])]
        kernel = bytearray(96)
        kernel[64:80] = prefix
        for site in symbols[0]['sites']:
            at = site - 0xc0000000
            kernel[at:at + 4] = thumb_bl(site, 0xc0000041)
        def read(a, n):
            return kernel[a - 0xc0000000:a - 0xc0000000 + n]
        before = bytes(kernel)
        self.assertEqual(t.guard_calls(kernel, symbols, read), symbols[0]['sites'])
        self.assertEqual(bytes(kernel), before)
        kernel[32] ^= 1
        invalid = bytes(kernel)
        with self.assertRaisesRegex(ValueError, 'callsite differs'):
            t.guard_calls(kernel, symbols, read)
        self.assertEqual(bytes(kernel), invalid)
        with self.assertRaisesRegex(ValueError, 'overlaps'):
            t.guard_calls(bytes(t.BASE - 0xc0000000 + 1), [], read)

    def test_payload_guard_rejects_mutation_and_normal_profile(self):
        with tempfile.TemporaryDirectory() as directory:
            p = Path(directory) / 'trace.bin'
            b = b'original fixture'; p.write_bytes(b)
            plan = dict(version=1, build='7E18', kernel_sha256=t.CONTRACTS['7E18'].kernel_sha256,
                        base=t.BASE, limit=t.LIMIT, bytes=len(b), crc32=zlib.crc32(b),
                        path=str(p), sha256=hashlib.sha256(b).hexdigest(), entry=t.BASE | 1,
                        trigger_polls=300, normal_profile=False, watchdog_enabled=False,
                        hardware_executed=False, restart_mode='launchd')
            self.assertIn('AHV_RESTART_TRACE_ENTRY', t.input_header(plan))
            with self.assertRaisesRegex(ValueError, 'Unreviewed'):
                t.validate_plan(dict(plan, normal_profile=True))
            for value in (True, 1, 'yes'):
                with self.subTest(ordinary_selector=value), self.assertRaisesRegex(
                        ValueError, 'Unreviewed ordinary selector'):
                    t.validate_plan(dict(plan, ordinary_selector=value))
            p.write_bytes(b[:-1] + b'!')
            with self.assertRaisesRegex(ValueError, 'hash differs'):
                t.validate_plan(plan)

    def test_wrappers_preserve_arguments_real_result_and_stage_order(self):
        with tempfile.TemporaryDirectory() as directory:
            d = Path(directory)
            (d / 'restart_abi.h').write_text('''
#define AHV_RESTART_CURRENT_THREAD fixture_thread
#define AHV_RESTART_LOG fixture_log
#define AHV_RESTART_DELAY fixture_call
#define AHV_RESTART_BOOT fixture_boot
#define AHV_RESTART_WRAPPERS WRAP(sync,fixture_call)
''')
            (d / 'fixture.c').write_text('''
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
static unsigned order, calls;
static uint32_t fixture_thread(void) {return 0x1234;}
static void fixture_log(const char *format,...) {
    (void)format;va_list args;va_start(args,format);
    (void)va_arg(args,const char *);unsigned edge=va_arg(args,unsigned);
    assert(edge==order%3);++order;va_end(args);
}
static uint32_t fixture_call(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    assert(order%3==1);++order;++calls;return a+2*b+3*c+4*d;
}
static void fixture_boot(uint32_t a,uint32_t b,uint32_t c) {
    assert(a==1 && !b && !c && order%3==1);++order;++calls;
}
#define AHV_RESTART_HOST_TEST 1
#define AHV_RESTART_KERNEL_BOOT_REPRO 1
#include "''' + str(t.SOURCE) + '''"
int main(void) {
 assert(ahv_restart_sync(7,8,9,10)==90 && order==3 && calls==1);
 assert(ahv_restart_delay(1,2,3,4)==30 && order==6 && calls==2);
 assert(ahv_restart_request()==-1);assert(order==9 && calls==3);return 0;
}
''')
            # Entry edge 0, real call, return edge 1: normalize expected log edge.
            p = d / 'fixture.c'
            p.write_text(p.read_text().replace('assert(edge==order%3)',
                                               'assert(edge==(order%3==0?0:1))'))
            subprocess.run(['clang', '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(d), str(p), '-o', str(d / 'fixture')],
                           check=True, capture_output=True)
            subprocess.run([str(d / 'fixture')], check=True, capture_output=True)

    def test_unknown_kernel_rejected_before_output(self):
        with tempfile.TemporaryDirectory() as directory:
            d = Path(directory);p=d/'fixture';p.write_bytes(b'original synthetic fixture')
            with self.assertRaisesRegex(ValueError, 'exact original'):
                t.build_trace(p,p,d/'out')
            self.assertFalse((d/'out').exists())

    def test_native_guards_check_both_full_modules_and_each_entry(self):
        policy=bytes(range(64));storage=bytes(reversed(range(64)))
        spec=dict(images={name:dict(base=base,bytes=len(blob),sha256=hashlib.sha256(blob).hexdigest())
                          for name,base,blob in [('policy',0x1000,policy),('storage',0x2000,storage)]},
                  symbols=[dict(name='drain',image='policy',address=0x1010,
                                prefix_sha256=hashlib.sha256(policy[16:32]).hexdigest()),
                           dict(name='storage_drain',image='storage',address=0x2021,
                                prefix_sha256=hashlib.sha256(storage[32:48]).hexdigest())])
        t.guard_native(policy,storage,spec)
        with self.assertRaisesRegex(ValueError,'image differs: storage'):
            t.guard_native(policy,storage[:-1]+b'!',spec)
        spec['symbols'][1]['address']+=2
        with self.assertRaisesRegex(ValueError,'prefix differs'):
            t.guard_native(policy,storage,spec)

    def test_native_trace_calls_real_drain_and_reset_with_original_arguments(self):
        with tempfile.TemporaryDirectory() as directory:
            d=Path(directory)
            (d/'restart_abi.h').write_text('''
#define AHV_RESTART_CURRENT_THREAD fixture_thread
#define AHV_RESTART_LOG logger
#define AHV_RESTART_DELAY delay
#define AHV_RESTART_BOOT boot
#define AHV_RESTART_WRAPPERS
#define AHV_RESTART_NATIVE_TRACE 1
#define AHV_RESTART_NATIVE_STORAGE_DRAIN drain
#define AHV_RESTART_NATIVE_HVC_RESET reset
#define AHV_RESTART_NATIVE_STATE ((uintptr_t)fixture_state)
#define AHV_RESTART_MAP_IO mapper
#define AHV_RESTART_MAP_DEVICE device_mapper
''')
            (d/'fixture.c').write_text('''
#include <assert.h>
#include <stdint.h>
static uint32_t fixture_state[80];static unsigned logs,drains,resets,arms;
static uint32_t drain_result=0xe00002bc;static int bad_map,bad_end,arm_error;
static uint32_t fixture_thread(void) {return 123;}
static void logger(const char *f,...) {(void)f;++logs;}
static uint32_t delay(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 (void)a;(void)b;(void)c;(void)d;return 0;
}
static void boot(uint32_t a,uint32_t b,uint32_t c) {(void)a;(void)b;(void)c;}
static uint32_t drain(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 assert(a==5 && b==6 && c==7 && d==8);++drains;return drain_result;
}
static uint32_t reset(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 assert(a==0xea122c00 && !b && !c && !d && arms==2 && !arm_error);
 ++resets;return 0;
}
static uintptr_t mapper(uintptr_t physical,uint32_t size) {
 assert(physical==0x01c20000 && size==4096);return bad_map?0:0xea122000;
}
static uintptr_t device_mapper(uintptr_t base,uintptr_t first,uintptr_t end,uint32_t flags) {
 assert(base==0xea122000 && first==0x01c20000 && end==0x01c21000 && flags==3);
 return base+4096-(bad_end?4:0);
}
static int fixture_arm(uintptr_t base) {
 assert(base==0xea122c00 && drains==2 && !drain_result);++arms;return arm_error;
}
#define ahv_a64_reset_watchdog_arm fixture_arm
#define AHV_RESTART_HOST_TEST 1
#define AHV_RESTART_KERNEL_BOOT_REPRO 1
#include "''' + str(t.SOURCE) + '''"
int main(void) {
 bad_map=1;assert(ahv_restart_prepare_watchdog()==-3);bad_map=0;
 bad_end=1;assert(ahv_restart_prepare_watchdog()==-3);bad_end=0;
 assert(!ahv_restart_prepare_watchdog() && !arms && !resets);
 assert(ahv_restart_native_drain(5,6,7,8)==0xe00002bc && drains==1);
 ahv_restart_native_request(42,0);assert(!arms && !resets);
 drain_result=0;assert(!ahv_restart_native_drain(5,6,7,8) && drains==2);
 arm_error=-1;ahv_restart_native_request(42,0);assert(arms==1 && !resets);
 arm_error=0;ahv_restart_native_request(42,0);assert(arms==2 && resets==1);
 return 0;
}
''')
            subprocess.run(['clang','-std=c17','-Wall','-Wextra','-Werror','-I',str(d),
                            str(d/'fixture.c'),'-o',str(d/'fixture')],check=True,capture_output=True)
            subprocess.run([str(d/'fixture')],check=True,capture_output=True)

    def test_launchd_handoff_owns_exact_init_reference_and_handles_absence(self):
        with tempfile.TemporaryDirectory() as directory:
            d=Path(directory)
            (d/'restart_abi.h').write_text('''
#define AHV_RESTART_CURRENT_THREAD fixture_thread
#define AHV_RESTART_LOG logger
#define AHV_RESTART_DELAY delay
#define AHV_RESTART_PROC_FIND find
#define AHV_RESTART_PSIGNAL signal_init
#define AHV_RESTART_PROC_RELE release
#define AHV_RESTART_WRAPPERS
''')
            (d/'fixture.c').write_text('''
#include <assert.h>
#include <stdint.h>
static uint32_t init;static unsigned finds,signals,releases,refs;
static uint32_t fixture_thread(void) {return 123;}
static void logger(const char *f,...) {(void)f;}
static uint32_t delay(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 (void)a;(void)b;(void)c;(void)d;return 0;
}
static uint32_t find(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 assert(a==1 && !b && !c && !d);++finds;if(init)++refs;return init;
}
static uint32_t signal_init(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 assert(a==init && b==15 && !c && !d && refs==1);++signals;return 0;
}
static uint32_t release(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
 assert(a==init && !b && !c && !d && refs==1);--refs;++releases;return 0;
}
#define AHV_RESTART_HOST_TEST 1
#include "''' + str(t.SOURCE) + '''"
int main(void) {
 assert(ahv_restart_request()==-2 && finds==1 && signals==0 && releases==0 && !refs);
 init=4321;assert(ahv_restart_request()==0 && finds==2 && signals==1 && releases==1 && !refs);
 return 0;
}
''')
            subprocess.run(['clang','-std=c17','-Wall','-Wextra','-Werror','-I',str(d),
                            str(d/'fixture.c'),'-o',str(d/'fixture')],check=True,capture_output=True)
            subprocess.run([str(d/'fixture')],check=True,capture_output=True)


if __name__ == '__main__':
    unittest.main()
