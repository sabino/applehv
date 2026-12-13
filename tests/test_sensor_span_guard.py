"""Exact sensor preflight: synthetic negatives and real QEMU A53 ATS/PAR."""
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-input/sensor_span_guard.c'
DEFINES = ['-DAHV_SENSOR_SPAN_GUARD=1', '-DAHV_INPUT_TRIAL_ADMISSION=1',
           '-DAHV_INPUT_TRIAL_SENSOR_ONLY=1', '-DAHV_TRIAL_SENSOR_BASE=0xc0880000u',
           '-DAHV_TRIAL_SENSOR_BYTES=0x4230u']
FLAGS = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm', '-Os',
         '-ffreestanding', '-fno-builtin', '-fno-pic', '-ffixed-r9',
         '-mfloat-abi=soft', '-mfpu=none', '-fno-stack-protector',
         '-fno-unwind-tables', '-Wall', '-Wextra', '-Werror']
MARKERS = ('REAL_ATS_SUPERSECTION_PASS', 'REAL_ATS_REPEAT_REJECTION_PASS',
           'REAL_ATS_SMALL_PAGE_PASS', 'REAL_ATS_LAST_PAGE_XN_REJECTION_PASS',
           'REAL_ATS_PXN_REJECTION_PASS', 'REAL_ATS_LAST_PAGE_FAULT_PASS',
           'REAL_ATS_FOREIGN_PA_REJECTION_PASS',
           'REAL_ATS_ALIAS_FAULT_BEFORE_DEREFERENCE_PASS',
           'REAL_ATS_READONLY_BSS_REJECTION_PASS',
           'REAL_ATS_MMIO_ATTRIBUTE_REJECTION_PASS',
           'REAL_IRQ_FIQ_PAR64_R9_RESTORATION_PASS',
           'QEMU_TCG_ORIGINAL_SENSOR_SPAN_GUARD_PASS')


def cpu_fixture(output):
    """One small original CPU fixture, with no firmware, disk or network."""
    out = Path(output)
    out.mkdir()
    commands = []

    def run(argv):
        argv = list(map(str, argv)); commands.append(argv)
        return subprocess.check_output(argv, cwd=out, stderr=subprocess.STDOUT,
                                       timeout=30)

    sources = [SOURCE, ROOT / 'tests/sensor_span_guard_cpu_test.c',
               ROOT / 'tests/sensor_span_guard_cpu_a32.S']
    objects = []
    for index, source in enumerate(sources):
        obj = out / f'a32-{index}.o'; objects.append(obj)
        run(['clang', *FLAGS, *DEFINES, '-c', source, '-o', obj])
    script = out / 'a32.ld'
    script.write_text('ENTRY(a32_start)\nSECTIONS { . = 0x40200000; '
        '.text : { KEEP(*(.text.boot)) *(.text*) } .rodata : { *(.rodata*) } '
        '.data : { *(.data*) } .bss (NOLOAD) : { __bss_start = .; '
        '*(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } '
        'ASSERT(. < 0x40300000, "fixture overflow") '
        '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n')
    run(['ld.lld', '-T', script, '-o', out / 'a32.elf', *objects])
    undefined = run(['llvm-nm', '--undefined-only', out / 'a32.elf']).decode()
    if undefined.strip():
        raise AssertionError(undefined)
    disassembly = run(['llvm-objdump', '-d', objects[0]]).decode()
    (out / 'guard-disassembly.txt').write_text(disassembly)
    run(['llvm-objcopy', '-O', 'binary', out / 'a32.elf', out / 'a32.bin'])
    blob = out / 'blob.S'
    blob.write_text('.section .a32_blob,"a"\n.incbin "a32.bin"\n')
    for name, source in [('entry', ROOT / 'tests/sensor_span_guard_cpu_entry.S'),
                         ('blob', blob)]:
        run(['clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
             '-c', source, '-o', out / (name + '.o')])
    script = out / 'entry.ld'
    script.write_text('ENTRY(_start)\nSECTIONS { . = 0x40080000; '
        '.text : { KEEP(*(.text.boot)) *(.text*) } .rodata : { *(.rodata*) } '
        'ASSERT(. < 0x40200000, "entry overflow") . = 0x40200000; '
        '.a32 : { KEEP(*(.a32_blob)) } /DISCARD/ : { *(.comment*) *(.eh_frame*) } }\n')
    elf = out / 'fixture.elf'
    run(['ld.lld', '-T', script, '-o', elf, out / 'entry.o', out / 'blob.o'])
    argv = ['qemu-system-aarch64', '-M', 'virt-11.1,virtualization=on,secure=off',
            '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '384M',
            '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-nic',
            'none', '-no-reboot', '-kernel', str(elf)]
    commands.append(argv)
    with subprocess.Popen(argv, cwd=out, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, text=True) as process:
        try:
            stdout, stderr = process.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            process.terminate()
            stdout, stderr = process.communicate(timeout=3)
    (out / 'serial.txt').write_text(stdout)
    (out / 'stderr.txt').write_text(stderr)
    report = dict(passed=tuple(stdout.splitlines()) == MARKERS,
        environment='QEMU virt Cortex-A53 TCG, original tables, one CPU, HCR.VM=0',
        physical_executed=False, apple_code_executed=False,
        real_ats_instructions=True, par_memory_attributes_validated=False,
        live_phone_mapping_proven=False, commands=commands,
        source_sha256={str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
                       for p in [*sources, SOURCE.with_suffix('.h'),
                                 ROOT / 'tests/sensor_span_guard_cpu_entry.S']},
        serial_sha256=hashlib.sha256(stdout.encode()).hexdigest(),
        elf_sha256=hashlib.sha256(elf.read_bytes()).hexdigest(),
        unresolved_symbols=undefined.strip(), markers=stdout.splitlines())
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


class SensorSpanGuardTests(unittest.TestCase):
    def test_original_host_register_and_descriptor_negatives(self):
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-span-') as directory:
            target = Path(directory) / 'test'
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                str(ROOT / 'tests/sensor_span_guard_test.c'), '-o', str(target)],
                check=True, capture_output=True, timeout=30)
            run = subprocess.run([str(target)], capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(run.stdout.strip(), 'SYNTHETIC_SENSOR_SPAN_GUARD_PASS')

    def test_actual_arm_at_instructions_and_restoration(self):
        self.assertTrue(all(shutil.which(p) for p in
            ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy', 'llvm-objdump',
             'qemu-system-aarch64')), 'ARM/QEMU tools required')
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-span-cpu-') as directory:
            out = Path(directory) / 'cpu'
            report = cpu_fixture(out)
            self.assertTrue(report['passed'], (out / 'serial.txt').read_text())
            dis = (out / 'guard-disassembly.txt').read_text()
            self.assertRegex(dis, r'mcr\s+p15, #0x0, r\d+, c7, c8, #0x0')
            self.assertRegex(dis, r'mrrc\s+p15, #0x0, r\d+, r\d+, c7')
            self.assertRegex(dis, r'mcrr\s+p15, #0x0, r\d+, r\d+, c7')
            self.assertIn('cpsid\tif', dis)
            self.assertNotRegex(dis, r'\bmcr\s+p15, #0x0, r\d+, c[1238],')
            self.assertNotRegex(dis, r'\br9\b')

    def test_wrong_span_rejected_by_compiler(self):
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-span-reject-') as directory:
            definitions = [d.replace('0x4230u', '0x4231u') for d in DEFINES]
            run = subprocess.run(['clang', *FLAGS, *definitions, '-c', str(SOURCE),
                                  '-o', str(Path(directory) / 'bad.o')],
                                 capture_output=True, text=True, timeout=30)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn('pinned five-page sensor wrapper', run.stderr)


if __name__ == '__main__':
    unittest.main()
