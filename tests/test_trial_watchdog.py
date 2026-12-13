"""Original trial watchdog guards, Device admission and compiled CPU checks."""
import copy
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from applehv.trial_watchdog_bindings import (TABLE, a64_branch,
                                           verify_trial_watchdog, verify_initializer)
from scripts.build_pinephone_trial_watchdog import ROOT, build
from scripts.patch_pinephone_xnu_watchdog_irq import thumb_branch


def fixture(profile):
    table = json.loads(TABLE.read_text()); s = table['profiles'][profile]
    initializer = bytearray(5998368)
    initializer[4:8] = a64_branch(0x40080004, 0x40080040)
    table['initializer']['accepted_images'] = [dict(bytes=len(initializer),
        sha256=hashlib.sha256(initializer).hexdigest())]
    kernel = bytes(8196096 if profile == 'iphone313' else 6726500)
    module = bytearray(65536)
    if profile != 'iphone313':
        branch = s['ns_timer_branch_offset']
        module[branch:branch + 4] = thumb_branch(s['module_base'] + branch, s['ns_timer_init'])
    module = bytes(module)
    for record in s['kernel_symbols'].values():
        record['prefix32_sha256'] = hashlib.sha256(bytes(32)).hexdigest()
    s['ns_timer_prefix32_sha256'] = hashlib.sha256(bytes(32)).hexdigest()
    s['init_before_sha256'] = s['signal_before_sha256'] = hashlib.sha256(bytes(4)).hexdigest()
    s['module_guard_sha256'] = hashlib.sha256(module[:s['module_guard_bytes']]).hexdigest()
    return table, bytes(initializer), kernel, module


class TrialWatchdogGuardTests(unittest.TestCase):
    def test_each_exact_profile_and_production_refusal(self):
        for profile in ('m68ap', 'n45ap', 'iphone313'):
            t, i, k, m = fixture(profile)
            self.assertEqual(verify_trial_watchdog(profile,i,k,m,trial=True,table=t),t['profiles'][profile])
            for trial in (False, None, 1, 'trial'):
                with self.assertRaisesRegex(ValueError,'explicit isolated'):
                    verify_trial_watchdog(profile,i,k,m,trial=trial,table=t)

    def test_hash_callable_and_owned_empty_slot_guards(self):
        for profile in ('m68ap', 'n45ap', 'iphone313'):
            t, i, k, m = fixture(profile)
            changed = bytearray(m); changed[10] ^= 1
            with self.assertRaisesRegex(ValueError,'adapter hash'):
                verify_trial_watchdog(profile,i,k,changed,trial=True,table=t)
            changed = bytearray(k)
            at=(t['profiles'][profile]['kernel_symbols']['io_map']['address']&~1)-0xc0000000
            changed[at] ^= 1
            with self.assertRaisesRegex(ValueError,'callable changed'):
                verify_trial_watchdog(profile,i,changed,m,trial=True,table=t)
            if profile != 'iphone313':
                changed=bytearray(m); changed[t['profiles'][profile]['slot'][0]]=1
                t['profiles'][profile]['module_guard_sha256']=hashlib.sha256(changed).hexdigest()
                with self.assertRaisesRegex(ValueError,'slot is occupied'):
                    verify_trial_watchdog(profile,i,k,changed,trial=True,table=t)

    def test_refuse_secure_helper_even_with_matching_prefix(self):
        for profile in ('m68ap', 'n45ap'):
            t,i,k,m=fixture(profile)
            t['profiles'][profile]['ns_timer_init'] = t['profiles'][profile]['module_base'] + 0x11
            with self.assertRaisesRegex(ValueError,'original nonsecure timer branch'):
                verify_trial_watchdog(profile,i,k,m,trial=True,table=t)

    def test_initializer_contract_even_with_refreshed_hash(self):
        t,i,_,_=fixture('m68ap')
        for offset in (4,0x3c6ec):
            bad=bytearray(i);bad[offset]^=1
            c=copy.deepcopy(t)
            c['initializer']['accepted_images'][0]['sha256']=hashlib.sha256(bad).hexdigest()
            with self.assertRaisesRegex(ValueError,'entry contract|slot is occupied'):
                verify_initializer(bad,table=c)
        for site,target in ((3,8),(4,9),(4,4+(1<<27)),(0x10000000,0)):
            with self.assertRaises(ValueError):a64_branch(site,target)


@unittest.skipUnless(shutil.which('cc'),'C compiler unavailable')
class TrialWatchdogDeviceTests(unittest.TestCase):
    def test_mapping_failure_register_guards_idempotence_and_no_writes(self):
        with tempfile.TemporaryDirectory(prefix='trial-wdog-c-') as folder:
            root=Path(folder);source=root/'test.c';output=root/'test'
            source.write_text(r'''
#include "trial_watchdog.h"
#include <assert.h>
#include <string.h>
_Alignas(4096) static uint32_t memory[1024];
static unsigned calls, mode;
static uintptr_t map(uintptr_t pa, uintptr_t size) {
    assert(pa==0x01c20000 && size==4096); calls++;
    return mode==1 ? 0 : (uintptr_t)memory + (mode==2 ? 4 : 0);
}
static uintptr_t device(uintptr_t va,uintptr_t start,uintptr_t end,uint32_t flags) {
    assert(va==(uintptr_t)memory && start==0x01c20000 && end==0x01c21000 && flags==3);
    return mode==3 ? va : va+4096;
}
int main(void) {
    AhvTrialWatchdog s={0};
    memory[(0xc00+0xb4)/4]=0xa5000001;
    memory[(0xc00+0xb8)/4]=0x5a0000bd;
    uint32_t before[1024];memcpy(before,memory,sizeof memory);
    assert(!ahv_trial_watchdog_prepare(0,map,device));
    assert(!ahv_trial_watchdog_prepare(&s,0,device));
    assert(!ahv_trial_watchdog_prepare(&s,map,0));
    for(mode=1;mode<=3;mode++) {
        assert(!ahv_trial_watchdog_prepare(&s,map,device));
        assert(!s.ready && !s.page && !ahv_trial_watchdog_allows(&s));
    }
    mode=0;memory[(0xc00+0xb4)/4]=0;
    assert(!ahv_trial_watchdog_prepare(&s,map,device));
    memory[(0xc00+0xb4)/4]=0xa5000001;
    memory[(0xc00+0xb8)/4]=0x21;
    assert(!ahv_trial_watchdog_prepare(&s,map,device));
    memory[(0xc00+0xb8)/4]=0x5a0000bd;
    assert(ahv_trial_watchdog_prepare(&s,map,device));
    assert(ahv_trial_watchdog_allows(&s));
    unsigned n=calls;assert(ahv_trial_watchdog_prepare(&s,map,device));assert(calls==n);
    assert(!memcmp(before,memory,sizeof memory));
    memory[(0xc00+0xb8)/4]=0x21;
    assert(!ahv_trial_watchdog_allows(&s));
    assert(!ahv_trial_watchdog_prepare(&s,map,device));assert(calls==n);
    s.ready=2;assert(!ahv_trial_watchdog_allows(&s));
    assert(!ahv_trial_watchdog_allows(0));
}
''')
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',
                '-DAHV_TRIAL_WDOG_HOST_TEST=1','-I',str(ROOT/'platform/native/pinephone-xnu-input'),
                str(source),str(ROOT/'platform/native/pinephone-xnu-input/trial_watchdog.c'),
                '-o',str(output)],check=True,capture_output=True)
            subprocess.run([str(output)],check=True,capture_output=True)


@unittest.skipUnless(shutil.which('clang') and shutil.which('ld.lld'),'ARM tools unavailable')
class TrialWatchdogCpuTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:import unicorn
        except ImportError:raise unittest.SkipTest('Unicorn CPU execution unavailable')
        cls.u=unicorn
        cls.temp=tempfile.TemporaryDirectory(prefix='trial-wdog-arm-',dir=ROOT/'work')
        cls.folder=Path(cls.temp.name)
        t,i,k,m=fixture('m68ap')
        for name,data in (('initializer.bin',i),('kernel.bin',k),('timer.bin',m)):
            (cls.folder/name).write_bytes(data)
        table=cls.folder/'table.json';table.write_text(json.dumps(t))
        with patch('scripts.build_pinephone_trial_watchdog.TABLE',table):
            cls.report=build(cls.folder/'initializer.bin',cls.folder/'output',profile='m68ap',
                kernel_path=cls.folder/'kernel.bin',module_path=cls.folder/'timer.bin')

    @classmethod
    def tearDownClass(cls):cls.temp.cleanup()

    def test_a64_entry_preserves_boot_registers_and_unrelated_fields(self):
        from unicorn import arm64_const as a
        u=self.u.Uc(self.u.UC_ARCH_ARM64,self.u.UC_MODE_ARM)
        u.mem_map(0x40080000,0x600000)
        u.mem_write(0x40080000,(self.folder/'output/initializer.bin').read_bytes())
        u.mem_map(0x01c20000,4096)
        u.mem_write(0x01c20cb4,struct.pack('<I',0x55550002))
        u.mem_write(0x01c20cb8,struct.pack('<I',0xa5a5a54c))
        regs=[getattr(a,'UC_ARM64_REG_X'+str(n)) for n in range(31)]
        values=[0x1000+n*0x111 for n in range(31)]
        for r,v in zip(regs,values):u.reg_write(r,v)
        u.reg_write(a.UC_ARM64_REG_SP,0x43210000)
        writes=[]
        u.hook_add(self.u.UC_HOOK_MEM_WRITE,lambda uc,access,address,size,value,data:writes.append((address,value)))
        u.emu_start(0x40080004,0x40080040,count=100)
        self.assertEqual(u.reg_read(a.UC_ARM64_REG_PC),0x40080040)
        for n,(r,v) in enumerate(zip(regs,values)):
            if n not in (16,17):self.assertEqual(u.reg_read(r),v)
        self.assertEqual(u.reg_read(a.UC_ARM64_REG_SP),0x43210000)
        self.assertEqual(writes,[(0x01c20cb4,0x55550001),(0x01c20cb8,0xa5a5a5bd),(0x01c20cb0,0x14af)])

    def test_irq_forwarding_and_refusal_to_extend_short_reset(self):
        from unicorn import arm_const as a
        symbols={k:int(v,16) for k,v in self.report['linked_symbols'].items()}
        for mode,cfg,stop,page,expected in (
            (0xb1,1,0,True,1),(0xabc000bd,0x55550001,0,True,1),
            (0x21,1,0,True,0),(0,1,0,True,0),(0xb1,0,0,True,0),
            (0xb1,1,2,True,0),(0xb1,1,0,False,0)):
            u=self.u.Uc(self.u.UC_ARCH_ARM,self.u.UC_MODE_ARM)
            u.mem_map(0xc06d0000,65536);u.mem_map(0x20000000,4096);u.mem_map(0x30000000,8192)
            u.mem_write(0xc06d0000,(self.folder/'output/timer.bin').read_bytes())
            u.mem_write(symbols['ahv_trial_wdog_page'],struct.pack('<I',0x20000000 if page else 0))
            u.mem_write(symbols['ahv_trial_reboot_status'],struct.pack('<I',stop))
            u.mem_write(0x200000b4,struct.pack('<I',cfg));u.mem_write(0x200000b8,struct.pack('<I',mode))
            regs=[getattr(a,'UC_ARM_REG_R'+str(n)) for n in range(13)]+[a.UC_ARM_REG_LR]
            values=[0xabc000+n for n in range(len(regs))]
            for r,v in zip(regs,values):u.reg_write(r,v)
            u.reg_write(a.UC_ARM_REG_SP,0x30001000)
            u.emu_start(symbols['ahv_trial_wdog_irq'],symbols['ahv_trial_original_signal'],count=100)
            self.assertEqual([u.reg_read(r) for r in regs],values)
            self.assertEqual(u.reg_read(a.UC_ARM_REG_SP),0x30001000)
            self.assertEqual(struct.unpack('<I',u.mem_read(symbols['ahv_trial_wdog_pets'],4))[0],expected)
            self.assertEqual(struct.unpack('<I',u.mem_read(0x200000b0,4))[0],0x14af if expected else 0)


class UnattendedWatchdogTests(unittest.TestCase):
    def test_deadline_wrap_and_sticky_expiry(self):
        with tempfile.TemporaryDirectory(prefix='unattended-wdog-') as folder:
            root=Path(folder);source=root/'test.c';output=root/'test'
            source.write_text(r'''
#include "unattended_watchdog.h"
#include <assert.h>
int main(void) {
    AhvUnattendedWatchdog s={0};
    assert(!ahv_unattended_watchdog_allows(0,0,24000000,120));
    assert(ahv_unattended_watchdog_allows(&s,100,24000000,120));
    assert(ahv_unattended_watchdog_allows(&s,2880000099ULL,24000000,120));
    assert(!ahv_unattended_watchdog_allows(&s,2880000100ULL,24000000,120));
    assert(!ahv_unattended_watchdog_allows(&s,100,24000000,120));
    s=(AhvUnattendedWatchdog){0};
    assert(ahv_unattended_watchdog_allows(&s,100,24000000,180));
    assert(ahv_unattended_watchdog_allows(&s,4320000099ULL,24000000,180));
    assert(!ahv_unattended_watchdog_allows(&s,4320000100ULL,24000000,180));
    assert(!ahv_unattended_watchdog_allows(&s,100,24000000,180));
    s=(AhvUnattendedWatchdog){0};
    assert(ahv_unattended_watchdog_allows(&s,UINT64_MAX-100,24000000,1));
    assert(ahv_unattended_watchdog_allows(&s,100,24000000,1));
    assert(!ahv_unattended_watchdog_allows(&s,23999900,24000000,1));
    s=(AhvUnattendedWatchdog){0};
    assert(!ahv_unattended_watchdog_allows(&s,0,25000000,120));
    assert(!ahv_unattended_watchdog_allows(&s,0,24000000,120));
    s=(AhvUnattendedWatchdog){0};
    assert(!ahv_unattended_watchdog_allows(&s,0,24000000,0));
    s=(AhvUnattendedWatchdog){0};
    assert(!ahv_unattended_watchdog_allows(&s,0,24000000,3601));
}
''')
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',
                '-fsanitize=undefined','-fno-sanitize-recover=all',
                '-I',str(ROOT/'platform/native/pinephone-xnu-input'),str(source),
                str(ROOT/'platform/native/pinephone-xnu-input/unattended_watchdog.c'),
                '-o',str(output)],check=True,capture_output=True)
            subprocess.run([str(output)],check=True,capture_output=True)

    def test_invalid_lease_rejected_before_input_or_output_access(self):
        for seconds in (0,-1,3601,True,1.5):
            with self.assertRaisesRegex(ValueError,'runtime lease'):
                build('/does-not-exist','/does-not-exist',unattended_seconds=seconds)
        with self.assertRaisesRegex(ValueError,'runtime lease'):
            build('/does-not-exist','/does-not-exist',unattended_seconds=120,stall_before_xnu=True)

    def test_compiled_bounded_irq_preserves_abi_and_stops_petting(self):
        try:import unicorn as ulib
        except ImportError:self.skipTest('Unicorn CPU execution unavailable')
        from unicorn import arm_const as a
        with tempfile.TemporaryDirectory(prefix='bounded-wdog-',dir=ROOT/'work') as folder:
            root=Path(folder);t,i,k,m=fixture('m68ap')
            for name,data in (('initializer.bin',i),('kernel.bin',k),('timer.bin',m)):
                (root/name).write_bytes(data)
            table=root/'table.json';table.write_text(json.dumps(t))
            with patch('scripts.build_pinephone_trial_watchdog.TABLE',table):
                report=build(root/'initializer.bin',root/'out',profile='m68ap',
                    kernel_path=root/'kernel.bin',module_path=root/'timer.bin',unattended_seconds=120)
            self.assertEqual(report['runtime_cutoff_seconds'],120)
            symbols={k:int(v,16) for k,v in report['linked_symbols'].items()}
            for allow,mode,expected in ((1,0xb1,1),(0,0xb1,0),(1,0x21,0)):
                u=ulib.Uc(ulib.UC_ARCH_ARM,ulib.UC_MODE_ARM)
                u.mem_map(0xc06d0000,65536);u.mem_map(0x20000000,4096);u.mem_map(0x30000000,8192)
                u.mem_write(0xc06d0000,(root/'out/timer.bin').read_bytes())
                u.mem_write(symbols['ahv_trial_wdog_page'],struct.pack('<I',0x20000000))
                u.mem_write(0x200000b4,struct.pack('<I',1));u.mem_write(0x200000b8,struct.pack('<I',mode))
                regs=[getattr(a,'UC_ARM_REG_R'+str(n)) for n in range(13)]+[a.UC_ARM_REG_LR]
                values=[0xabc000+n for n in range(len(regs))]
                for reg,val in zip(regs,values):u.reg_write(reg,val)
                u.reg_write(a.UC_ARM_REG_SP,0x30001000)
                def deadline_stub(uc,address,size,data):
                    if address==(symbols['ahv_trial_deadline_allow']&~1):
                        uc.reg_write(a.UC_ARM_REG_R0,allow);uc.reg_write(a.UC_ARM_REG_PC,uc.reg_read(a.UC_ARM_REG_LR))
                u.hook_add(ulib.UC_HOOK_CODE,deadline_stub)
                u.emu_start(symbols['ahv_trial_wdog_irq'],symbols['ahv_trial_original_signal'],count=150)
                self.assertEqual([u.reg_read(reg) for reg in regs],values)
                self.assertEqual(u.reg_read(a.UC_ARM_REG_SP),0x30001000)
                self.assertEqual(struct.unpack('<I',u.mem_read(symbols['ahv_trial_wdog_pets'],4))[0],expected)
                self.assertEqual(struct.unpack('<I',u.mem_read(0x200000b0,4))[0],0x14af if expected else 0)
