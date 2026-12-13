"""Exact original observer forwarding/publication and A32 register fixtures."""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'
ARM_FLAGS = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-fno-unwind-tables',
             '-Os', '-Wall', '-Wextra', '-Werror']
HOST_ABI = '''
int fake_exec(void *,void *,void *);
int fake_image(void *);
int fake_hw(void *,void *,int,void *);
void fake_prepare(void *,uint32_t);
void *fake_current(void);
uint32_t fake_pid(void *);
uint32_t fake_version(void *);
const char *fake_name(void *);
uint64_t fake_tick(void);
void *fake_child(void);
void ahv_observer_test_before_publish(unsigned);
#define AHV_OBSERVER_CALL_EXEC(p,a,r) fake_exec(p,a,r)
#define AHV_OBSERVER_CALL_IMAGE(i) fake_image(i)
#define AHV_OBSERVER_CALL_HW_MACHINE(o,a,n,r) fake_hw(o,a,n,r)
#define AHV_OBSERVER_CALL_PREPARE_EXIT(p,s) fake_prepare(p,s)
#define AHV_OBSERVER_CURRENT_PROCESS() fake_current()
#define AHV_OBSERVER_READ_PID(p) fake_pid(p)
#define AHV_OBSERVER_READ_VERSION(p) fake_version(p)
#define AHV_OBSERVER_READ_NAME(p) fake_name(p)
#define AHV_OBSERVER_TICK() fake_tick()
#define AHV_OBSERVER_IMAGE_CHILD() fake_child()
#define AHV_OBSERVER_HW_MACHINE_OID 0xc022100cu
'''
ARM_ABI = '''
#define AHV_OBSERVER_CALL_EXEC(p,a,r) ((int(*)(void*,void*,void*))0x120101u)(p,a,r)
#define AHV_OBSERVER_CALL_IMAGE(i) ((int(*)(void*))0x120201u)(i)
#define AHV_OBSERVER_CALL_HW_MACHINE(o,a,n,r) ((int(*)(void*,void*,int,void*))0x120301u)(o,a,n,r)
#define AHV_OBSERVER_CALL_PREPARE_EXIT(p,s) ((void(*)(void*,uint32_t))0x120401u)(p,s)
#define AHV_OBSERVER_CURRENT_PROCESS() ((void*(*)(void))0x120501u)()
#define AHV_OBSERVER_READ_PID(p) ((uint32_t(*)(void*))0x120601u)(p)
#define AHV_OBSERVER_READ_VERSION(p) ((uint32_t(*)(void*))0x120701u)(p)
#define AHV_OBSERVER_READ_NAME(p) ((const char*(*)(void*))0x120801u)(p)
#define AHV_OBSERVER_TICK() ((uint64_t(*)(void))0x120901u)()
#define AHV_OBSERVER_HW_MACHINE_OID 0xc022100cu
#define AHV_OBSERVER_START_FLAGS 1u
'''
GUARD_HOST_ABI = '''
int fake_stock_hw(void *,void *,int,void *);
uint32_t fake_kernel_cpsr(void);
void *fake_thread(void);
uintptr_t fake_upcb(void *);
const volatile uint32_t *fake_regs(void *);
int fake_copyin(uint32_t,void *,unsigned);
void ahv_observer_test_query_before_publish(unsigned);
#define AHV_OBSERVER_STOCK_HW_MACHINE(o,a,n,r) fake_stock_hw(o,a,n,r)
#define AHV_OBSERVER_KERNEL_CPSR() fake_kernel_cpsr()
#define AHV_OBSERVER_CURRENT_THREAD() fake_thread()
#define AHV_OBSERVER_THREAD_UPCB(t) fake_upcb(t)
#define AHV_OBSERVER_GET_USER_REGS(t) fake_regs(t)
#define AHV_OBSERVER_COPYIN(u,o,n) fake_copyin(u,o,n)
'''
GUARD_ARM_ABI = '''
#define AHV_OBSERVER_STOCK_HW_MACHINE(o,a,n,r) ((int(*)(void*,void*,int,void*))0x120a01u)(o,a,n,r)
#define AHV_OBSERVER_KERNEL_CPSR() ({ uint32_t v; __asm__ volatile("mrs %0,cpsr":"=r"(v));v; })
#define AHV_OBSERVER_CURRENT_THREAD() ((void*(*)(void))0x120b01u)()
#define AHV_OBSERVER_THREAD_UPCB(t) ((uintptr_t)*(const volatile uint32_t *)((const unsigned char *)(t)+0x324u))
#define AHV_OBSERVER_GET_USER_REGS(t) ((const volatile uint32_t*(*)(void*))0x120c01u)(t)
#define AHV_OBSERVER_COPYIN(u,o,n) ((int(*)(uint32_t,void*,unsigned))0x120d01u)(u,o,n)
'''


class ProcessObserverTests(unittest.TestCase):
    def test_actual_activation_caller_guard_sanitized(self):
        cases = ('positive', 'product', 'caller', 'pc', 'lr', 'number', 'mode',
                 'thumb', 'endian', 'irq', 'kmode', 'kendian', 'thread', 'upcb',
                 'thread-align', 'thread-wrap', 'regs', 'align', 'low', 'high', 'wrap',
                 'sp', 'sp-reverse', 'chain',
                 'chain-return', 'frame1-high', 'copy0', 'copy1', 'names', 'oid',
                 'cap', 'nested', 'dump', 'outputs')
        with tempfile.TemporaryDirectory(prefix='applehv-query-caller-host-') as tmp:
            root = Path(tmp)
            (root / 'observer_abi.h').write_text(HOST_ABI + GUARD_HOST_ABI +
                '#define AHV_OBSERVER_START_FLAGS 0u\n'
                '#define AHV_OBSERVER_ACTIVATION_CALLER_GUARD 1\n')
            executable = root / 'guard'
            subprocess.run(['clang', '-std=c11', '-O1', '-g', '-Wall', '-Wextra',
                            '-Werror', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                            '-DAHV_PROCESS_OBSERVER_TEST=1', '-I', str(root), '-I', str(SOURCE),
                            str(SOURCE / 'process_observer.c'),
                            str(ROOT / 'tests/process_observer_test.c'), '-o', str(executable)],
                           check=True, capture_output=True, text=True)
            env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=1',
                       UBSAN_OPTIONS='halt_on_error=1')
            for case in cases:
                with self.subTest(case=case):
                    run = subprocess.run([str(executable), 'guard-' + case], env=env,
                                         check=True, capture_output=True, text=True)
                    self.assertIn('PASS process-observer guard-' + case, run.stdout)

    def test_actual_wrappers_sanitized(self):
        compiler = shutil.which('clang') or shutil.which('cc')
        self.assertIsNotNone(compiler)
        cases = ('forward', 'names', 'oid', 'instances', 'status', 'overflow',
                 'nested', 'dump', 'outputs')
        with tempfile.TemporaryDirectory(prefix='applehv-process-observer-host-') as tmp:
            root = Path(tmp)
            for flags in (0, 1):
                (root / 'observer_abi.h').write_text(HOST_ABI +
                    f'#define AHV_OBSERVER_START_FLAGS {flags}u\n')
                executable = root / f'fixture-{flags}'
                subprocess.run([compiler, '-std=c11', '-O1', '-g', '-Wall', '-Wextra',
                                '-Werror', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                                '-DAHV_PROCESS_OBSERVER_TEST=1', '-I', str(root), '-I', str(SOURCE),
                                str(SOURCE / 'process_observer.c'),
                                str(ROOT / 'tests/process_observer_test.c'), '-o', str(executable)],
                               check=True, capture_output=True, text=True)
                env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=1',
                           UBSAN_OPTIONS='halt_on_error=1')
                for case in cases:
                    with self.subTest(start_flags=flags, case=case):
                        run = subprocess.run([str(executable), case], env=env, check=True,
                                             capture_output=True, text=True)
                        self.assertIn(f'PASS process-observer {case}', run.stdout)

    def arm_build(self, root, mode, guard=None):
        (root / 'observer_abi.h').write_text(ARM_ABI +
            (GUARD_ARM_ABI if guard else '') +
            (f'#define AHV_OBSERVER_ACTIVATION_CALLER_GUARD {guard}\n' if guard is not None else ''))
        output = root / f'observer-{mode}.o'
        subprocess.run(['clang', *ARM_FLAGS, f'-m{mode}', '-I', str(root),
                        '-I', str(SOURCE), '-c', str(SOURCE / 'process_observer.c'),
                        '-o', str(output)], check=True, capture_output=True, text=True)
        script = root / f'{mode}.ld'
        script.write_text('SECTIONS { . = 0xc0890000; .text : { *(.text*) *(.rodata*) '
                          '*(.data*) *(.bss*) } . = ALIGN(4); observer_end = .; '
                          '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
                          'ASSERT(observer_end <= 0xc08a0000, "observer overflow")\n')
        elf = root / f'{mode}.elf'
        subprocess.run(['ld.lld', '-T', str(script), '--entry=ahv_observer_image_wrapper',
                        str(output), '-o', str(elf)], check=True, capture_output=True, text=True)
        symbols = {parts[2]: int(parts[0], 16)
                   for line in subprocess.check_output(['llvm-nm', '-an', str(elf)], text=True).splitlines()
                   if len(parts := line.split()) == 3}
        raw = root / f'{mode}.bin'
        subprocess.run(['llvm-objcopy', '-O', 'binary', str(elf), str(raw)], check=True,
                       capture_output=True, text=True)
        return output, elf, symbols, raw.read_bytes()

    def test_arm_and_thumb_closed_native_abi(self):
        with tempfile.TemporaryDirectory(prefix='applehv-process-observer-arm-') as tmp:
            root = Path(tmp)
            for mode in ('arm', 'thumb'):
                with self.subTest(mode=mode):
                    obj, elf, symbols, raw = self.arm_build(root, mode)
                    self.assertEqual(subprocess.check_output(['llvm-nm', '-u', str(elf)], text=True), '')
                    self.assertLessEqual(symbols['observer_end'], 0xc08a0000)
                    self.assertEqual(len(raw), symbols['observer_end'] - 0xc0890000)
                    assembly = subprocess.check_output(['llvm-objdump', '-d', str(obj)], text=True)
                    self.assertRegex(assembly, r'\bmov(?:\.w)?\s+r[0-7], r8\b')
                    self.assertRegex(assembly, r'\b(?:ldrex|ldaex)\b')
                    self.assertRegex(assembly, r'\b(?:strex|stlex)\b')
                    self.assertNotRegex(assembly, r'\b(?:mov|ldr|pop|ldm|add|sub)[^\n]*\br9,')
                    relocs = subprocess.check_output(['llvm-readelf', '-r', str(elf)], text=True)
                    self.assertIn('There are no relocations', relocs)

    def test_caller_guard_native_closure_and_zero_default_identity(self):
        with tempfile.TemporaryDirectory(prefix='applehv-query-caller-native-') as tmp:
            root = Path(tmp)
            for mode in ('arm', 'thumb'):
                with self.subTest(mode=mode):
                    obj, _, _, _ = self.arm_build(root, mode)
                    absent = obj.read_bytes()
                    obj, _, _, _ = self.arm_build(root, mode, 0)
                    self.assertEqual(absent, obj.read_bytes())
                    obj, elf, symbols, raw = self.arm_build(root, mode, 1)
                    self.assertEqual(subprocess.check_output(['llvm-nm', '-u', str(elf)], text=True), '')
                    self.assertLessEqual(symbols['observer_end'], 0xc08a0000)
                    self.assertEqual(len(raw), symbols['observer_end'] - 0xc0890000)
                    assembly = subprocess.check_output(['llvm-objdump', '-d', str(obj)], text=True)
                    self.assertRegex(assembly, r'\bmrs\s+r[0-9]+, (?:apsr|cpsr)\b')
                    self.assertNotRegex(assembly, r'\b(?:mov|ldr|pop|ldm|add|sub)[^\n]*\br9,')
                    self.assertIn('There are no relocations', subprocess.check_output(
                        ['llvm-readelf', '-r', str(elf)], text=True))

    def test_real_a32_current_user_frame_and_bounded_copyin(self):
        from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_MODE_THUMB, UC_HOOK_CODE
        from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                                     UC_ARM_REG_R3, UC_ARM_REG_R8, UC_ARM_REG_R9,
                                     UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC,
                                     UC_ARM_REG_CPSR, UC_CPU_ARM_MAX)
        with tempfile.TemporaryDirectory(prefix='applehv-query-caller-a32-') as tmp:
            root = Path(tmp)
            for mode in ('arm', 'thumb'):
                with self.subTest(mode=mode):
                    _, _, symbols, raw = self.arm_build(root, mode, 1)
                    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB if mode == 'thumb' else UC_MODE_ARM)
                    cpu.ctl_set_cpu_model(UC_CPU_ARM_MAX)
                    for base, size in ((0xc0890000, 0x10000), (0xc0100000, 0x1000),
                                       (0x120000, 0x10000), (0x200000, 0x10000),
                                       (0x300000, 0x10000), (0x70001000, 0x1000)):
                        cpu.mem_map(base, size)
                    cpu.mem_write(0xc0890000, raw)
                    cpu.mem_write(0x200000, b'lockdownd\0')
                    thread, frame, stop = 0xc0100000, 0x70001000, 0x12ff00
                    callbacks = []
                    copied = []
                    fail_copy = 0

                    def hook(machine, address, size, unused):
                        if address == stop:
                            machine.emu_stop()
                            return
                        if not 0x120100 <= address <= 0x120d00 or address % 0x100:
                            return
                        callbacks.append(address)
                        self.assertEqual(machine.reg_read(UC_ARM_REG_R9), 0xdead9009)
                        if address in (0x120300, 0x120a00):
                            self.assertEqual([machine.reg_read(r) for r in
                                              (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)],
                                             [0xc022100c, 0x1234, 1, 0x5678])
                            value = 11 if address == 0x120300 else 37
                        elif address == 0x120500:
                            value = 0x202000
                        elif address in (0x120600, 0x120700, 0x120800):
                            self.assertEqual(machine.reg_read(UC_ARM_REG_R0), 0x202000)
                            value = {0x120600: 18, 0x120700: 7, 0x120800: 0x200000}[address]
                        elif address == 0x120900:
                            value = 0x55667788
                            machine.reg_write(UC_ARM_REG_R1, 0x11223344)
                        elif address == 0x120b00:
                            value = thread
                        elif address == 0x120c00:
                            self.assertEqual(machine.reg_read(UC_ARM_REG_R0), thread)
                            value = thread + 0x1cc
                        elif address == 0x120d00:
                            source, output, count = [machine.reg_read(r) for r in
                                                     (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2)]
                            self.assertEqual(count, 8)
                            copied.append(source)
                            self.assertLessEqual(len(copied), 2)
                            value = 14 if len(copied) == fail_copy else 0
                            if not value:
                                machine.mem_write(output, bytes(machine.mem_read(source, count)))
                        else:
                            self.fail(f'unexpected callback {address:x}')
                        machine.reg_write(UC_ARM_REG_R0, value)
                        machine.reg_write(UC_ARM_REG_PC, machine.reg_read(UC_ARM_REG_LR))

                    cpu.hook_add(UC_HOOK_CODE, hook)

                    def call(name, args):
                        cpu.reg_write(UC_ARM_REG_CPSR, 0x13 | (0x20 if mode == 'thumb' else 0))
                        cpu.reg_write(UC_ARM_REG_SP, 0x30fff0)
                        cpu.reg_write(UC_ARM_REG_LR, stop | (mode == 'thumb'))
                        cpu.reg_write(UC_ARM_REG_R8, 0xdead8008)
                        cpu.reg_write(UC_ARM_REG_R9, 0xdead9009)
                        for register, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1,
                                                    UC_ARM_REG_R2, UC_ARM_REG_R3), args):
                            cpu.reg_write(register, value)
                        cpu.emu_start(symbols[name] | (mode == 'thumb'), stop, count=30000)
                        self.assertEqual(cpu.reg_read(UC_ARM_REG_R8), 0xdead8008)
                        self.assertEqual(cpu.reg_read(UC_ARM_REG_R9), 0xdead9009)
                        self.assertEqual(cpu.reg_read(UC_ARM_REG_SP), 0x30fff0)
                        return cpu.reg_read(UC_ARM_REG_R0)

                    for index, (caller, copy_fault, foreign_upcb, wrong_pc) in enumerate(
                            ((0x95f8, 0, False, False), (0xb448, 0, False, False),
                             (0x95f8, 1, False, False), (0x95f8, 2, False, False),
                             (0x95f8, 0, True, False), (0x95f8, 0, False, True))):
                        regs = [0] * 20
                        regs[7], regs[12], regs[13] = frame, 202, frame - 0x14
                        regs[14], regs[15], regs[16] = 0x33ab6989, 0x33aaf02c + int(wrong_pc), 0x10
                        cpu.mem_write(thread + 0x1cc, struct.pack('<20I', *regs))
                        cpu.mem_write(thread + 0x324, struct.pack('<I', thread + 0x1cc + 4 * foreign_upcb))
                        cpu.mem_write(frame, struct.pack('<2I', frame + 0x64, 0x33adf6d5))
                        cpu.mem_write(frame + 0x64, struct.pack('<2I', 0x70002000, caller))
                        callbacks.clear()
                        copied.clear()
                        fail_copy = copy_fault
                        selected = index == 0
                        self.assertEqual(call('ahv_observer_hw_machine_wrapper',
                                              [0xc022100c, 0x1234, 1, 0x5678]), 11 if selected else 37)
                        self.assertEqual(callbacks.count(0x120300), int(selected))
                        self.assertEqual(callbacks.count(0x120a00), int(not selected))
                        self.assertEqual(copied, [] if foreign_upcb or wrong_pc else
                                         [frame] if copy_fault == 1 else [frame, frame + 0x64])
                        if foreign_upcb:
                            self.assertNotIn(0x120c00, callbacks)
                        self.assertEqual(call('ahv_observer_copy_query', [index, 0x204000]), 0)
                        row = bytes(cpu.mem_read(0x204000, 72))
                        self.assertEqual(struct.unpack_from('<3I', row), (index + 1, 18, 7))
                        self.assertEqual(struct.unpack_from('<Q', row, 16)[0], 0x1122334455667788)
                        self.assertEqual(struct.unpack_from('<iI', row, 64),
                                         (11 if selected else 37, int(selected)))

    def test_real_a32_r8_child_and_fixed_r9(self):
        from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_MODE_THUMB, UC_HOOK_CODE
        from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                                     UC_ARM_REG_R3, UC_ARM_REG_R8, UC_ARM_REG_R9,
                                     UC_ARM_REG_R12, UC_ARM_REG_SP, UC_ARM_REG_LR,
                                     UC_ARM_REG_PC, UC_CPU_ARM_MAX)
        with tempfile.TemporaryDirectory(prefix='applehv-process-observer-register-') as tmp:
            root = Path(tmp)
            for mode in ('arm', 'thumb'):
                with self.subTest(mode=mode):
                    _, _, symbols, raw = self.arm_build(root, mode)
                    machine = Uc(UC_ARCH_ARM, UC_MODE_THUMB if mode == 'thumb' else UC_MODE_ARM)
                    machine.ctl_set_cpu_model(UC_CPU_ARM_MAX)
                    machine.mem_map(0xc0890000, 0x10000)
                    machine.mem_write(0xc0890000, raw)
                    machine.mem_map(0x120000, 0x10000)
                    machine.mem_map(0x200000, 0x10000)
                    machine.mem_map(0x300000, 0x10000)
                    machine.mem_write(0x200000, b'lockdownd\x00')
                    stop = 0x12ff00
                    expected_child = 0x202000
                    calls = []

                    def hook(cpu, address, size, unused):
                        if address == stop:
                            cpu.emu_stop()
                            return
                        if not 0x120100 <= address <= 0x120900 or address % 0x100:
                            return
                        calls.append(address)
                        self.assertEqual(cpu.reg_read(UC_ARM_REG_R9), 0xdead9009)
                        if address == 0x120200:
                            self.assertEqual(cpu.reg_read(UC_ARM_REG_R0), 0xabcdef00)
                            value = 0
                        elif address in (0x120600, 0x120700, 0x120800):
                            self.assertEqual(cpu.reg_read(UC_ARM_REG_R0), expected_child)
                            value = {0x120600: 18, 0x120700: 777, 0x120800: 0x200000}[address]
                        elif address == 0x120900:
                            value = 0x55667788
                            cpu.reg_write(UC_ARM_REG_R1, 0x11223344)
                        else:
                            self.fail(f'unexpected callback {address:x}')
                        cpu.reg_write(UC_ARM_REG_R0, value)
                        cpu.reg_write(UC_ARM_REG_R2, 0xcccc0002)
                        cpu.reg_write(UC_ARM_REG_R3, 0xcccc0003)
                        cpu.reg_write(UC_ARM_REG_R12, 0xcccc0012)
                        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

                    machine.hook_add(UC_HOOK_CODE, hook)

                    def call(name, args):
                        machine.reg_write(UC_ARM_REG_SP, 0x30fff0)
                        machine.reg_write(UC_ARM_REG_LR, stop | (mode == 'thumb'))
                        machine.reg_write(UC_ARM_REG_R8, expected_child)
                        machine.reg_write(UC_ARM_REG_R9, 0xdead9009)
                        for register, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1), args):
                            machine.reg_write(register, value)
                        entry = symbols[name] | (mode == 'thumb')
                        machine.emu_start(entry, stop, count=20000)
                        self.assertEqual(machine.reg_read(UC_ARM_REG_R8), expected_child)
                        self.assertEqual(machine.reg_read(UC_ARM_REG_R9), 0xdead9009)
                        self.assertEqual(machine.reg_read(UC_ARM_REG_SP), 0x30fff0)
                        return machine.reg_read(UC_ARM_REG_R0)

                    self.assertEqual(call('ahv_observer_image_wrapper', [0xabcdef00]), 0)
                    self.assertEqual(calls, [0x120200, 0x120800, 0x120600, 0x120700, 0x120900])
                    self.assertEqual(call('ahv_observer_copy_event', [0, 0x204000]), 0)
                    event = bytes(machine.mem_read(0x204000, 48))
                    self.assertEqual(struct.unpack_from('<4I', event), (1, 2, 18, 777))
                    self.assertEqual(struct.unpack_from('<Q', event, 16)[0], 0x1122334455667788)
                    self.assertEqual(event[32:48], b'lockdownd' + b'\0' * 7)


if __name__ == '__main__':
    unittest.main()
