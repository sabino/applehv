"""Opt-in EP0 boundary observations; original synthetic actual-C fixtures."""
from pathlib import Path
import os
import re
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'
SANITIZER_ENV = {**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'}  # Tool ptrace; fixtures allocate no heap.


class UsbEp0TraceTests(unittest.TestCase):
    def test_bounded_trace_fresh_boundaries_widths_and_unchanged_protocol(self):
        cc = shutil.which('cc')
        self.assertIsNotNone(cc)
        with tempfile.TemporaryDirectory(prefix='applehv-ep0-trace-') as tmp:
            signatures = []
            access_counts = []
            bulk_signatures = []
            bulk_access_counts = []
            for enabled in (False, True):
                binary = Path(tmp) / str(enabled)
                flags = ['-DAHV_USB_EP0_TRACE=1', '-DAHV_USB_EP0_TRACE_HOST_TEST=1'] if enabled else []
                subprocess.run([cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                                '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                                *flags, '-I', str(SOURCE), str(ROOT / 'tests/usb_ep0_trace_test.c'),
                                str(SOURCE / 'musb_pio.c'), str(SOURCE / 'native_controller.c'),
                                str(SOURCE / 'transfers.c'), '-o', str(binary)],
                               check=True, capture_output=True, text=True)
                run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10, env=SANITIZER_ENV)
                self.assertEqual(run.returncode, 0, run.stderr)
                signatures.append(run.stdout.splitlines()[0])
                match = re.search(r'^ACCESS_COUNTS reads=(\d+) writes=(\d+)$', run.stdout, re.MULTILINE)
                self.assertIsNotNone(match, run.stdout)
                access_counts.append(tuple(map(int, match.groups())))
                bulk_match = re.search(r'^BULK_OP_SIGNATURE .+$', run.stdout, re.MULTILINE)
                self.assertIsNotNone(bulk_match, run.stdout)
                bulk_signatures.append(bulk_match.group())
                bulk_counts = re.search(r'^BULK_ACCESS_COUNTS reads=(\d+) writes=(\d+)$', run.stdout, re.MULTILINE)
                self.assertIsNotNone(bulk_counts, run.stdout)
                bulk_access_counts.append(tuple(map(int, bulk_counts.groups())))
                self.assertIn('SYNTHETIC_USB_EP0_TRACE_' + ('PASS' if enabled else 'OFF_PASS'), run.stdout)
            self.assertEqual(signatures[0], signatures[1])
            self.assertEqual(bulk_signatures[0], bulk_signatures[1])
            self.assertEqual(bulk_access_counts[0], bulk_access_counts[1])
            # Two IN SETUPs add INDEX+CSR reads at SERVICE_RX and send; reset
            # adds save/readback/CSR reads and exactly two INDEX writes.
            self.assertEqual(access_counts[1], (access_counts[0][0] + 11, access_counts[0][1] + 2))

    def test_freeze_under_gate_dump_once_outside_gate_at_fault_or_cutoff(self):
        with tempfile.TemporaryDirectory(prefix='applehv-ep0-dump-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n')
            for quiet in (False, True):
                binary = root / str(quiet)
                subprocess.run([shutil.which('cc'), '-std=c17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-DAHV_USB_EP0_TRACE=1', '-DAHV_USB_TRIAL_NATIVE_TIMER=1',
                            *(['-DAHV_USB_TRIAL_QUIET=1'] if quiet else []),
                            '-DAHV_USB_TRANSPORT_TRIAL_HOST_TEST=1', '-I', str(SOURCE), '-I', str(root),
                            str(ROOT / 'tests/usb_ep0_trace_trial_test.c'),
                            str(SOURCE / 'native_transport_trial.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
                for scenario in ('fault', 'cutoff', 'gate-failure', 'activity', 'cutoff-gate-failure', 'overflow', 'early-error', 'packets', 'packet-overflow', 'packet-invalid', 'packet-zero', 'packet-large'):
                    with self.subTest(quiet=quiet, scenario=scenario):
                        run = subprocess.run([str(binary), scenario], capture_output=True, text=True, timeout=10, env=SANITIZER_ENV)
                        self.assertEqual(run.returncode, 0, run.stderr)
                        self.assertEqual(run.stdout.strip(), 'SYNTHETIC_USB_EP0_TRACE_DUMP_PASS')

    def test_native_default_and_explicit_zero_objects_identical(self):
        clang = shutil.which('clang')
        self.assertIsNotNone(clang)
        with tempfile.TemporaryDirectory(prefix='applehv-ep0-off-') as tmp:
            root = Path(tmp)
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm', '-mfloat-abi=soft',
                     '-mfpu=none', '-ffixed-r9', '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                     '-fno-pic', '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror', '-I', str(SOURCE)]
            for enabled in (False, True):
                out = root / str(enabled)
                extra = ['-DAHV_USB_EP0_TRACE=0'] if enabled else []
                subprocess.run([clang, *flags, *extra, '-c', str(SOURCE / 'musb_pio.c'), '-o', str(out)],
                               check=True, capture_output=True, text=True)
            self.assertEqual((root / 'False').read_bytes(), (root / 'True').read_bytes())

    def test_opt_in_dump_limits_preserve_ram_and_newest_tail(self):
        with tempfile.TemporaryDirectory(prefix='applehv-ep0-bounded-dump-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n')
            binary = root / 'bounded'
            subprocess.run([shutil.which('cc'), '-std=c17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-DAHV_USB_EP0_TRACE=1', '-DAHV_USB_TRIAL_NATIVE_TIMER=1',
                            '-DAHV_USB_TRIAL_QUIET=1', '-DAHV_USB_TRANSPORT_TRIAL_HOST_TEST=1',
                            '-DAHV_USB_TRIAL_TRACE_HEAD_LIMIT=32', '-DAHV_USB_TRIAL_TRACE_TAIL_LIMIT=16',
                            '-I', str(SOURCE), '-I', str(root),
                            str(ROOT / 'tests/usb_ep0_trace_trial_test.c'),
                            str(SOURCE / 'native_transport_trial.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            for scenario in ('bounded', 'overflow', 'early-error', 'cutoff', 'cutoff-gate-failure', 'packet-large'):
                with self.subTest(scenario=scenario):
                    run = subprocess.run([str(binary), scenario], capture_output=True, text=True,
                                         timeout=10, env=SANITIZER_ENV)
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertEqual(run.stdout.splitlines()[-1], 'SYNTHETIC_USB_EP0_TRACE_DUMP_PASS')
                    if scenario == 'bounded':
                        match = re.fullmatch(r'SYNTHETIC_USB_EP0_BOUNDED bytes=(\d+) head=32 tail=16 first-error=1 packets=8',
                                             run.stdout.splitlines()[0])
                        self.assertIsNotNone(match, run.stdout)
                        self.assertLessEqual(int(match.group(1)), 18000)

    def test_dump_limits_reject_invalid_capacity(self):
        with tempfile.TemporaryDirectory(prefix='applehv-ep0-limit-guard-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n')
            for macro, value in (('HEAD', 0), ('HEAD', 513), ('TAIL', 0), ('TAIL', 65)):
                with self.subTest(macro=macro, value=value):
                    result = subprocess.run([shutil.which('cc'), '-std=c17', '-DAHV_USB_EP0_TRACE=1',
                        '-DAHV_USB_TRANSPORT_TRIAL_HOST_TEST=1',
                        f'-DAHV_USB_TRIAL_TRACE_{macro}_LIMIT={value}',
                        '-I', str(SOURCE), '-I', str(root), '-c',
                        str(SOURCE / 'native_transport_trial.c'), '-o', str(root / 'invalid.o')],
                        capture_output=True, text=True, timeout=10)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn('Diagnostic ' + macro.lower() + ' limit must fit', result.stderr)

    def test_diagnostic_callbacks_are_outside_gate_and_ordered(self):
        with tempfile.TemporaryDirectory(prefix='applehv-usb-diagnostic-glue-') as tmp:
            root = Path(tmp)
            (root / 'trial_abi.h').write_text(
                '#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n'
                'void ahv_test_diagnostic_poll(void);\n'
                'void ahv_test_diagnostic_prepare(void);\n'
                'void ahv_test_diagnostic_snapshot(AhvUsbPrint);\n'
                '#define AHV_USB_KERNEL_DIAGNOSTIC_POLL ahv_test_diagnostic_poll\n'
                '#define AHV_USB_KERNEL_DIAGNOSTIC_PREPARE_DUMP ahv_test_diagnostic_prepare\n'
                '#define AHV_USB_KERNEL_SNAPSHOT_DUMP ahv_test_diagnostic_snapshot\n')
            binary = root / 'glue'
            subprocess.run([shutil.which('cc'), '-std=c17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-DAHV_USB_EP0_TRACE=1', '-DAHV_USB_TRIAL_NATIVE_TIMER=1',
                            '-DAHV_USB_TRIAL_QUIET=1', '-DAHV_USB_TRANSPORT_TRIAL_HOST_TEST=1',
                            '-DAHV_USB_TRIAL_TRACE_HEAD_LIMIT=32', '-DAHV_USB_TRIAL_TRACE_TAIL_LIMIT=16',
                            '-DAHV_USB_TRIAL_ACTIVE_SECONDS=160', '-DAHV_TEST_DIAGNOSTIC_GLUE=1',
                            '-I', str(SOURCE), '-I', str(root), str(ROOT / 'tests/usb_ep0_trace_trial_test.c'),
                            str(SOURCE / 'native_transport_trial.c'), '-o', str(binary)],
                           check=True, capture_output=True, text=True)
            for scenario in ('bounded', 'cutoff', 'fault', 'cutoff-gate-failure', 'gate-failure', 'packet-large'):
                with self.subTest(scenario=scenario):
                    run = subprocess.run([str(binary), scenario], capture_output=True, text=True,
                                         timeout=10, env=SANITIZER_ENV)
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertEqual(run.stdout.splitlines()[-1], 'SYNTHETIC_USB_EP0_TRACE_DUMP_PASS')

    def test_quiet_arm_hooks_preserve_submit_abort_results_and_default_objects(self):
        from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
        from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                                      UC_ARM_REG_R3, UC_ARM_REG_R9, UC_ARM_REG_SP,
                                      UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_CPSR)
        from applehv.usb_bindings import emit_usb_header
        from tests.test_usb_bindings import UsbBindingTests

        profile, _, read = UsbBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-usb-quiet-arm-') as tmp:
            root = Path(tmp)
            (root / 'usb_abi.h').write_text(emit_usb_header(profile, read))
            (root / 'trial_abi.h').write_text('#define AHV_USB_TRIAL_SYNTHETIC_SERIAL "' + 'a' * 40 + '"\n')
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
                     '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-fno-unwind-tables',
                     '-Os', '-Wall', '-Wextra', '-Werror', '-DAHV_USB_EP0_TRACE=1',
                     '-DAHV_USB_TRIAL_NATIVE_TIMER=1', '-I', str(SOURCE), '-I', str(root)]
            objects = {}
            for quiet in (None, 0, 1):
                objects[quiet] = {}
                for name in ('native_publication.c', 'native_transport_trial.c'):
                    out = root / (str(quiet) + '-' + name + '.o')
                    extra = [] if quiet is None else [f'-DAHV_USB_TRIAL_QUIET={quiet}']
                    subprocess.run(['clang', *flags, *extra, '-c', str(SOURCE / name), '-o', str(out)],
                                   check=True, capture_output=True, text=True)
                    objects[quiet][name] = out
            for name in objects[None]:
                self.assertEqual(objects[None][name].read_bytes(), objects[0][name].read_bytes())
            dependencies = []
            for name in ('native_controller.c', 'transfers.c', 'usb_mem.c'):
                out = root / (name + '.o')
                subprocess.run(['clang', *flags, '-c', str(SOURCE / name), '-o', str(out)],
                               check=True, capture_output=True, text=True)
                dependencies.append(out)
            script = root / 'fixture.ld'
            script.write_text('SECTIONS { . = 0xc1000000; .text : { *(.text*) *(.rodata*) '
                              '*(.data*) *(.bss*) *(COMMON) } /DISCARD/ : { *(.ARM.exidx*) '
                              '*(.ARM.extab*) *(.comment*) } }\n')
            results = []
            for quiet in (None, 1):
                elf, flat = root / (str(quiet) + '.elf'), root / (str(quiet) + '.bin')
                subprocess.run(['ld.lld', '-T', str(script), str(objects[quiet]['native_publication.c']),
                                *map(str, dependencies), '-o', str(elf)],
                               check=True, capture_output=True, text=True)
                self.assertEqual(subprocess.check_output(['llvm-nm', '-u', str(elf)]).strip(), b'')
                symbols = {}
                for row in subprocess.check_output(['llvm-nm', '-an', str(elf)], text=True).splitlines():
                    fields = row.split()
                    if len(fields) == 3:
                        symbols[fields[2]] = int(fields[0], 16)
                subprocess.run(['llvm-objcopy', '-O', 'binary', str(elf), str(flat)],
                               check=True, capture_output=True, text=True)
                uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
                for address, size in ((0xc1000000, 0x10000), (0xc2000000, 0x10000),
                                      (0xc3000000, 0x1000), (0x80000000, 0x10000)):
                    uc.mem_map(address, size)
                uc.mem_write(0xc1000000, flat.read_bytes())
                owner, request, logger, stop = 0xc2000000, 0xc2000100, 0xc3000000, 0xc3000100
                word = lambda value: struct.pack('<I', value & 0xffffffff)
                uc.mem_write(symbols['object'], word(owner))
                uc.mem_write(symbols['print'], word(logger))
                uc.mem_write(request, word(0x80))
                uc.mem_write(request + 0x1c, word(18))
                calls, logs = [], []
                outcome = [0]

                def stub(machine, address, size, context):
                    if address == logger:
                        logs.append(bytes(machine.mem_read(machine.reg_read(UC_ARM_REG_R0), 160)).split(b'\0')[0])
                    elif address == symbols['ahv_usb_controller_submit']:
                        calls.append(('submit', machine.reg_read(UC_ARM_REG_R1), machine.reg_read(UC_ARM_REG_R2),
                                      machine.reg_read(UC_ARM_REG_R3)))
                    elif address == symbols['ahv_usb_controller_abort']:
                        calls.append(('abort', machine.reg_read(UC_ARM_REG_R1), machine.reg_read(UC_ARM_REG_R2)))
                    else:
                        return
                    machine.reg_write(UC_ARM_REG_R0, outcome[0] & 0xffffffff)
                    machine.reg_write(UC_ARM_REG_PC, machine.reg_read(UC_ARM_REG_LR))

                uc.hook_add(UC_HOOK_CODE, stub)

                def invoke(name, arg, rc=0):
                    outcome[0] = rc
                    uc.reg_write(UC_ARM_REG_CPSR, 0x13)
                    uc.reg_write(UC_ARM_REG_R0, owner)
                    uc.reg_write(UC_ARM_REG_R1, arg)
                    uc.reg_write(UC_ARM_REG_R9, 0x11223344)
                    uc.reg_write(UC_ARM_REG_SP, 0x8000fff0)
                    uc.reg_write(UC_ARM_REG_LR, stop)
                    uc.emu_start(symbols[name], stop, count=10000)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_PC), stop)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_R9), 0x11223344)
                    return uc.reg_read(UC_ARM_REG_R0)

                self.assertEqual(invoke('hook_submit', request), 0)
                self.assertEqual(invoke('hook_submit', request, -5), 0xe00002bc)
                invoke('hook_abort', 0x80, -5)
                uc.mem_write(request + 0x14, word(1))
                self.assertEqual(invoke('hook_submit', request), 0xe00002c7)
                self.assertEqual(calls, [('submit', 0x80, request, 18), ('submit', 0x80, request, 18),
                                         ('abort', 0x80, 0xfffffff9)])
                report = bytes(uc.mem_read(symbols['report'], 76))
                self.assertEqual(struct.unpack_from('<I', report, 40)[0], 1)
                self.assertEqual(len(logs), 0 if quiet else 3)
                results.append((calls, report))
            self.assertEqual(results[0], results[1])
