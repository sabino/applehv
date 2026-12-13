"""Retained trial admission: synthetic races and real compiled ARM CPSR guards."""
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-input'
SCENARIOS = ('identity', 'hash', 'irq', 'mode', 'cpu', 'interrupt', 'null-service',
             'ready-race', 'late-worker', 'in-flight', 'self-stop', 'rearm-race',
             'ready-overlap', 'repeat-ready', 'overflow-active', 'overflow-admitted',
             'underflow', 'wrong-leave', 'cleanup-failure', 'unclean-report',
             'operation-error', 'poll-retry', 'masked-report', 'bad-cancel', 'no-cleanup',
             *(f'guard-{i}' for i in range(6)), *(f'word-{i}' for i in range(1, 7)))


class InputTrialAdmissionTests(unittest.TestCase):
    def test_retained_queue_worker_and_cleanup_counterexamples(self):
        compiler = shutil.which('cc')
        self.assertTrue(compiler, 'Host C compiler required')
        with tempfile.TemporaryDirectory(prefix='applehv-input-admission-') as directory:
            target = Path(directory) / 'test'
            result = subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra',
                '-Wpedantic', '-Werror', '-fsanitize=undefined',
                '-fno-sanitize-recover=all', str(ROOT / 'tests/input_trial_admission_test.c'),
                '-o', str(target)], capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)
            for scenario in SCENARIOS:
                with self.subTest(scenario=scenario):
                    run = subprocess.run([str(target), scenario], capture_output=True,
                                         text=True, timeout=10)
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertEqual(run.stdout.strip(), 'SYNTHETIC_INPUT_TRIAL_ADMISSION_PASS')

    def test_real_arm_context_mask_and_freestanding_closure(self):
        from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
        from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_SP
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3
        compiler, linker, nm, objcopy = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy'))
        self.assertTrue(compiler and linker and nm and objcopy, 'ARM tools required')
        with tempfile.TemporaryDirectory(prefix='applehv-input-admission-arm-') as directory:
            out = Path(directory)
            header = out / 'abi.h'
            header.write_text('#define AHV_INPUT_TRIAL_ADMISSION 1\n'
                              '#define AHV_INPUT_ALLOCATE_CALL 0xc002aad1u\n'
                              '#define AHV_INPUT_ENTER_DELAYED 0xc002ae39u\n'
                              '#define AHV_INPUT_BUTTON_VTABLE 0xc065ad80u\n')
            obj, elf, flat = (out / n for n in ('admission.o', 'admission.elf', 'admission.bin'))
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                     '-Os', '-ffreestanding', '-fno-builtin', '-fno-pic', '-ffixed-r9',
                     '-mfloat-abi=soft', '-mfpu=none', '-fno-stack-protector',
                     '-fno-unwind-tables', '-Wall', '-Wextra', '-Werror']
            run = subprocess.run([compiler, *flags, '-include', str(header), '-c',
                str(SOURCE / 'trial_admission.c'), '-o', str(obj)], capture_output=True,
                text=True, timeout=30)
            self.assertEqual(run.returncode, 0, run.stderr)
            ld = out / 'admission.ld'
            ld.write_text('SECTIONS { . = 0xc0900000; .text : { *(.text*) *(.rodata*) '
                          '*(.data*) *(.bss*) } /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n')
            subprocess.run([linker, '-T', str(ld), '--entry=ahv_input_trial_report', str(obj),
                            '-o', str(elf)], check=True, capture_output=True, timeout=30)
            undefined = subprocess.check_output([nm, '--undefined-only', str(elf)], text=True)
            self.assertEqual(undefined.strip(), '')
            subprocess.run([objcopy, '-O', 'binary', str(elf), str(flat)], check=True,
                           capture_output=True, timeout=30)
            symbols = {}
            for line in subprocess.check_output([nm, '--defined-only', '--format=posix', str(elf)], text=True).splitlines():
                fields = line.split()
                if len(fields) >= 3:
                    symbols[fields[0]] = int(fields[2], 16)
            for irq_masked, interrupt_stack, mode in ((False, False, 0x13),
                                                       (True, False, 0x13),
                                                       (False, True, 0x13),
                                                       (False, False, 0x12)):
                with self.subTest(irq_masked=irq_masked, interrupt_stack=interrupt_stack, mode=mode):
                    uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
                    uc.mem_map(0xc0000000, 0x01000000)
                    uc.mem_write(0xc0900000, flat.read_bytes())
                    # Synthetic stock predicate only. This fixture does not
                    # inspect Apple firmware or claim its code guards passed.
                    uc.mem_write(0xc0069648, bytes.fromhex('01207047' if interrupt_stack else '00207047'))
                    state = symbols['r']
                    values = [1, 76, 1, 0, 0, 0, 1, 1, 0, 0] + [0] * 9
                    uc.mem_write(state, struct.pack('<19I', *values))
                    cpsr = mode | (0x80 if irq_masked else 0)
                    stack, stop, output = 0xc0ffe000, 0xc0ef0000, 0xc0ee0000
                    uc.reg_write(UC_ARM_REG_CPSR, cpsr)
                    uc.reg_write(UC_ARM_REG_SP, stack)
                    for register, value in ((UC_ARM_REG_R1, 0x11223344),
                                            (UC_ARM_REG_R2, 0x55667788),
                                            (UC_ARM_REG_R3, 0x99aabbcc)):
                        uc.reg_write(register, value)
                    uc.reg_write(UC_ARM_REG_LR, stop)
                    uc.emu_start(symbols['ahv_input_trial_callback_enter'], stop, count=100000)
                    rc = uc.reg_read(UC_ARM_REG_R0)
                    normal = not irq_masked and not interrupt_stack and mode == 0x13
                    self.assertEqual(rc, 0 if normal else 0xfffffffe)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_SP), stack)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_CPSR) & 0xff, cpsr)
                    self.assertEqual(struct.unpack('<I', uc.mem_read(state + 16, 4))[0], int(normal))
                    # Cached report must preserve incoming IRQ state even when
                    # no operation can be admitted in that state.
                    uc.reg_write(UC_ARM_REG_R0, output)
                    uc.reg_write(UC_ARM_REG_LR, stop)
                    uc.emu_start(symbols['ahv_input_trial_report'], stop, count=100000)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_R0), 0)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_CPSR) & 0xff, cpsr)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_SP), stack)
                    self.assertEqual(struct.unpack('<I', uc.mem_read(output + 16, 4))[0], int(normal))


if __name__ == '__main__':
    unittest.main()
