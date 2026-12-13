"""Execute the actual optional ARM RSB cable reader with synthetic MMIO."""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest

from applehv.input_bindings import emit_input_header
from applehv.native_bindings import TABLE

ROOT = Path(__file__).resolve().parents[1]


class NativeUsbCableTests(unittest.TestCase):
    def test_compiled_reader_vbus_failures_and_nested_irq_state(self):
        from unicorn import (Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_MEM_READ,
                             UC_HOOK_MEM_WRITE, UC_MEM_WRITE)
        from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_R0,
                                       UC_ARM_REG_SP, UC_ARM_REG_LR)
        tools = {name: shutil.which(name) for name in ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy')}
        self.assertTrue(all(tools.values()))
        source = ROOT / 'platform/native/pinephone-xnu-input'
        profile = next(p for p in json.loads(TABLE.read_text())['profiles'].values()
                       if p['kernel_sha256'].startswith('f36a88d6'))
        with tempfile.TemporaryDirectory(prefix='ahv-cable-arm-') as folder:
            work = Path(folder)
            (work / 'abi.h').write_text(emit_input_header(profile) +
                '\n#define AHV_HARDWARE_TRIAL_RUN 0x30000000u\n'
                '#define AHV_TRIAL_SENSOR_BASE 0x30000000u\n'
                '#define AHV_TRIAL_SENSOR_BYTES 4u\n#define AHV_TRIAL_SENSOR_CRC32 0u\n'
                '#define AHV_TRIAL_USB_BASE 0x30000000u\n'
                '#define AHV_TRIAL_USB_BYTES 4u\n#define AHV_TRIAL_USB_CRC32 0u\n')
            command = [tools['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                       '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                       '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                       '-fno-pic', '-ffunction-sections', '-fdata-sections', '-Os',
                       '-Wall', '-Wextra', '-Werror', '-include', str(work / 'abi.h'),
                       '-DAHV_NATIVE_BATTERY=1', '-DAHV_USB_INPUT_SOURCE_MA=900',
                       '-DAHV_HARDWARE_TRIAL_CABLE_READ=1', '-c', str(source / 'native_buttons.c'),
                       '-o', str(work / 'input.o')]
            subprocess.run(command, check=True, capture_output=True, text=True)
            (work / 'link.ld').write_text('SECTIONS { . = 0x10000; .text : { *(.text*) } '
                '.rodata : { *(.rodata*) } .data : { *(.data*) } '
                '.bss : { *(.bss*) *(COMMON) } /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) } }')
            subprocess.run([tools['ld.lld'], '--gc-sections', '--entry=ahv_trial_usb_cable_read',
                            '-T', str(work / 'link.ld'), str(work / 'input.o'), '-o', str(work / 'input.elf')],
                           check=True, capture_output=True, text=True)
            undefined = subprocess.check_output([tools['llvm-nm'], '-u', str(work / 'input.elf')], text=True)
            self.assertEqual(undefined.strip(), '')
            symbols = {parts[2]: int(parts[0], 16) for line in subprocess.check_output(
                [tools['llvm-nm'], '-an', str(work / 'input.elf')], text=True).splitlines()
                if len(parts := line.split()) == 3}
            subprocess.run([tools['llvm-objcopy'], '-O', 'binary', str(work / 'input.elf'),
                            str(work / 'input.bin')], check=True)
            blob = (work / 'input.bin').read_bytes()
            self.assertLess(len(blob), 4096)
            for mask in (0x13, 0x93):
                for sample, expected in ((0, 0), (0xc0, 0), (0x20, 0), (0x10, 0), (0x30, 1),
                                         (0xf0, 1), ('failure', None), ('stopping', None),
                                         ('unmapped', None), ('null', None)):
                    with self.subTest(mask=mask, sample=sample):
                        uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
                        uc.mem_map(0x10000, 0x10000); uc.mem_write(0x10000, blob)
                        uc.mem_map(0x10000000, 4096); uc.mem_map(0x20000000, 4096)
                        uc.mem_write(symbols['rsb'], struct.pack('<I', 0 if sample == 'unmapped' else 0x10000000))
                        uc.mem_write(symbols['native_power_stopping'], struct.pack('<I', sample == 'stopping'))
                        uc.mem_write(0x18000, b'\xcc')
                        state = {'started': False, 'writes': []}

                        def mmio(cpu, access, address, size, value, _):
                            self.assertTrue(cpu.reg_read(UC_ARM_REG_CPSR) & 0x80)
                            offset = address - 0x10000000
                            if access == UC_MEM_WRITE:
                                state['writes'].append((offset, value))
                                self.assertIn(offset, (0, 0xc, 0x10, 0x2c, 0x30))
                                if offset == 0 and value == 0x80:
                                    state['started'] = True
                            else:
                                if offset == 0:
                                    cpu.mem_write(address, bytes(4))
                                elif offset == 0xc:
                                    cpu.mem_write(address, struct.pack('<I', 2 if sample == 'failure' else 1))
                                elif offset == 0x1c:
                                    cpu.mem_write(address, struct.pack('<I', sample if isinstance(sample, int) else 0))

                        uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, mmio,
                                    begin=0x10000000, end=0x10000fff)
                        uc.reg_write(UC_ARM_REG_CPSR, mask); uc.reg_write(UC_ARM_REG_SP, 0x1f000)
                        uc.reg_write(UC_ARM_REG_LR, 0x20000000)
                        uc.reg_write(UC_ARM_REG_R0, 0 if sample == 'null' else 0x18000)
                        uc.emu_start(symbols['ahv_trial_usb_cable_read'], 0x20000000, count=10000)
                        result = uc.reg_read(UC_ARM_REG_R0)
                        self.assertEqual(uc.reg_read(UC_ARM_REG_CPSR) & 0xff, mask)
                        self.assertEqual(result, 0 if expected is not None else
                                         (0xfffffffe if sample == 'null' else 0xfffffffc))
                        self.assertEqual(uc.mem_read(0x18000, 1), bytes([expected if expected is not None else 0xcc]))
                        if expected is not None or sample == 'failure':
                            self.assertTrue(state['started'])
                            self.assertIn((0x2c, 0x8b), state['writes'])
                            self.assertIn((0x30, 0x002d0000), state['writes'])
                            self.assertIn((0x10, 0), state['writes'])
                        else:
                            self.assertEqual(state['writes'], [])
