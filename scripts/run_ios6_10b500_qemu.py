#!/usr/bin/env python3
"""Bounded QEMU-only 10B500 entry. No physical devices, disks or network."""
import argparse
import json
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.firmware import inspect_macho  # noqa: E402
from applehv.device_tree import (parse_apple_tree, remove_apple_subtree_bytes,
                               replace_apple_property_bytes)  # noqa: E402
from applehv import ios6_10b500_qemu as contract  # noqa: E402


def run(qemu, kernel, tree, dtb, out, timeout=10, phase='stock'):
    inputs = {key: Path(path).resolve(strict=True) for key, path in
              {'qemu': qemu, 'kernel': kernel, 'tree': tree, 'dtb': dtb}.items()}
    out = out.resolve()
    private = (ROOT / 'work').resolve()
    if private not in out.parents:
        raise ValueError('Diagnostic output must be below ignored work/')
    if not 0 < timeout <= 60:
        raise ValueError('Timeout must be in (0, 60] seconds')
    if phase not in ('stock', 'console', 'timer', 'platform'):
        raise ValueError('Unknown diagnostic phase')
    if shutil.disk_usage(ROOT).free <= contract.FREE_SPACE_MINIMUM:
        raise ValueError('Less than 100 GB free; refusing a new diagnostic')
    out.mkdir(parents=True, exist_ok=False)
    sources = [Path(__file__), ROOT / 'applehv/ios6_10b500_qemu.py',
               ROOT / 'platform/baremetal/pinephone-kernel-entry/a32.S',
               *(ROOT / 'platform/baremetal/pinephone-a32-irq-probe' / name
                 for name in ('a32.ld', 'start.S', 'link.ld'))]
    report = {'schema_version': 1, 'build': contract.BUILD, 'phase': phase,
              'physical_executed': False, 'storage_attached': False,
              'network_attached': False, 'stock_iboot_handoff_captured': False,
              'bootargs_version': 5, 'bootargs_version_firmware_confirmed': True,
              'kernel_modified': False,
              'iphone_os_booted': False, 'source_sha256': {
                  str(path.relative_to(ROOT)): contract.sha256(path.read_bytes())
                  for path in sources}, 'input_sha256': {}, 'commands': []}
    try:
        report['input_sha256'] = {name: contract.sha256(path.read_bytes())
                                  for name, path in inputs.items()}
        binary = inputs['kernel'].read_bytes()
        staged = contract.stage_kernel(binary, inspect_macho(inputs['kernel']))
        tree_data = inputs['tree'].read_bytes()
        if contract.sha256(tree_data) != contract.TREE_SHA256:
            raise ValueError('Only the preserved 10B500 N88 device tree is supported')
        report['apple_tree_nodes'] = sum(1 for _ in parse_apple_tree(tree_data).walk())
        tools = {name: shutil.which(name) for name in ('clang', 'ld.lld', 'llvm-objcopy')}
        if not all(tools.values()):
            raise RuntimeError('clang, ld.lld and llvm-objcopy are required')

        def execute(argv):
            command = list(map(str, argv))
            report['commands'].append(command)
            subprocess.run(command, cwd=out, check=True, capture_output=True, text=True)

        if phase != 'stock':
            tree_data = contract.omit_archived_blank_nvram_proxy(tree_data)
            # The IPSW tree declares a zero-size/address PRAM placeholder. No
            # Apple PRAM exists on this QEMU board; do not publish one or map 0.
            tree_data = remove_apple_subtree_bytes(tree_data, ('device-tree', 'pram'))
            report['tree_changes'] = [
                {'omit_archived_placeholder': 'device-tree/chosen/nvram-proxy-data',
                 'verified_bytes': 8192, 'verified_all_zero': True,
                 'stock_branch': '0x802671dc -> 0x80267222'},
                {'remove_absent_hardware': 'device-tree/pram'}]
            native = ROOT / 'platform/native'
            adapter_sources = [native / 'ios6-10b500-qemu/console-entry.S',
                               native / 'ios6-10b500-qemu/console.c',
                               native / 'pinephone-xnu-console/early_uart.c']
            report['source_sha256'].update({str(path.relative_to(ROOT)):
                                           contract.sha256(path.read_bytes())
                                           for path in adapter_sources})
            (out / 'module.ld').write_text(
                f'xnu_io_map = {contract.CONSOLE_BINDINGS["xnu_io_map"]:#x};\n'
                f'SECTIONS {{ . = {contract.CONSOLE_CODE_VIRTUAL:#x};\n'
                '.text : { *(.text*) *(.rodata*) }\n'
                '. = ALIGN(4); module_text_end = .;\n'
                f'. = {contract.MODULE_VIRTUAL:#x};\n'
                '.data : { *(.data*) }\n.bss : { *(.bss*) *(COMMON) }\n'
                '. = ALIGN(4); module_end = .;\n'
                '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) } }\n'
                f'ASSERT(module_text_end <= {contract.CONSOLE_CODE_VIRTUAL + contract.CONSOLE_CODE_BYTES:#x}, '
                '"console code overflow")\n'
                f'ASSERT(module_end < {contract.MODULE_VIRTUAL + contract.MODULE_BYTES:#x}, '
                '"module overflow")\n')
            objects = []
            for source in adapter_sources:
                obj = out / (source.name + '.o')
                objects.append(obj)
                execute([tools['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                         '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                         '-marm' if source.suffix == '.S' else '-mthumb',
                         '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                         '-fno-pic', '-O2', '-Wall', '-Wextra', '-Werror', '-I',
                         native / 'pinephone-xnu-console', '-c', source, '-o', obj])
            execute([tools['ld.lld'], '-T', out / 'module.ld', '-o', out / 'module.elf', *objects])
            nm = shutil.which('llvm-nm')
            if not nm:
                raise RuntimeError('llvm-nm is required for adapter binding')
            undefined = subprocess.check_output([nm, '-u', out / 'module.elf'], text=True)
            if undefined.strip():
                raise ValueError('Unresolved adapter symbols')
            symbol_text = subprocess.check_output([nm, out / 'module.elf'], text=True)
            symbols = {words[2]: int(words[0], 16) for line in symbol_text.splitlines()
                       if len(words := line.split()) == 3}
            execute([tools['llvm-objcopy'], '-O', 'binary', out / 'module.elf', out / 'module.raw'])
            module = (out / 'module.raw').read_bytes()
            if len(module) > contract.MODULE_BYTES:
                raise ValueError('Adapter escapes its slot')
            (out / 'module.bin').write_bytes(bytes(contract.MODULE_BYTES))
            staged, changes = contract.console_veneers(staged, symbols, module)
            report.update(kernel_modified=True, changes=changes,
                          adapter_symbols={key: hex(value) for key, value in symbols.items()},
                          module_sha256=contract.sha256((out / 'module.bin').read_bytes()))
        if phase in ('timer', 'platform'):
            for name in ('timebase-frequency', 'fixed-frequency'):
                tree_data = replace_apple_property_bytes(
                    tree_data, ('device-tree', 'cpus', 'cpu0'), name,
                    struct.pack('<I', 24000000))
                report['tree_changes'].append({'property': 'cpu0/' + name,
                                                'value': 24000000})
            timer_sources = [native / 'ios6-10b500-qemu/timer-entry.S',
                             native / 'ios6-10b500-qemu/timer.c']
            report['source_sha256'].update({str(path.relative_to(ROOT)):
                                           contract.sha256(path.read_bytes())
                                           for path in timer_sources})
            (out / 'timer.ld').write_text(
                ''.join(f'{name} = {value:#x};\n' for name, value in
                        contract.TIMER_BINDINGS.items()) +
                f'SECTIONS {{ . = {contract.TIMER_CODE_VIRTUAL:#x};\n'
                f'.text {contract.TIMER_CODE_VIRTUAL:#x} : SUBALIGN(4) '
                '{ KEEP(*(.text.timer_entry)) *(.text*) *(.rodata*) }\n'
                '. = ALIGN(4); timer_text_end = .;\n'
                f'. = {contract.TIMER_DATA_VIRTUAL:#x};\n'
                '.data : { *(.data*) }\n.bss : { *(.bss*) *(COMMON) }\n'
                '. = ALIGN(4); timer_data_end = .;\n'
                '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) } }\n'
                f'ASSERT(timer_text_end <= {contract.TIMER_CODE_VIRTUAL + contract.TIMER_CODE_BYTES:#x}, '
                '"timer code overflow")\n'
                f'ASSERT(timer_data_end <= {contract.MODULE_VIRTUAL + contract.MODULE_BYTES:#x}, '
                '"timer data overflow")\n')
            timer_objects = []
            for source in timer_sources:
                obj = out / (source.name + '.o')
                timer_objects.append(obj)
                execute([tools['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                         '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                         '-marm' if source.suffix == '.S' else '-mthumb',
                         '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                         '-fno-pic', '-Oz', '-Wall', '-Wextra', '-Werror',
                         '-c', source, '-o', obj])
            execute([tools['ld.lld'], '-T', out / 'timer.ld', '-o', out / 'timer.elf',
                     *timer_objects])
            if subprocess.check_output([nm, '-u', out / 'timer.elf'], text=True).strip():
                raise ValueError('Unresolved timer symbols')
            timer_symbols = {words[2]: int(words[0], 16) for line in
                             subprocess.check_output([nm, out / 'timer.elf'], text=True).splitlines()
                             if len(words := line.split()) == 3}
            execute([tools['llvm-objcopy'], '-O', 'binary', out / 'timer.elf', out / 'timer.raw'])
            timer_code = (out / 'timer.raw').read_bytes()
            staged, timer_changes = contract.timer_adapter(staged, timer_symbols, timer_code)
            report['changes'].extend(timer_changes)
            report['adapter_symbols'].update({key: hex(value) for key, value in timer_symbols.items()})
        if phase == 'platform':
            arm_io = next(node for node in parse_apple_tree(tree_data).children
                          if node.property('name') == b'arm-io\0')
            for node in arm_io.children:
                name = node.property('name').split(b'\0')[0].decode('ascii')
                if name == 'uart0':
                    continue
                tree_data = remove_apple_subtree_bytes(tree_data, ('device-tree', 'arm-io', name))
                report['tree_changes'].append({'remove_absent_hardware': 'arm-io/' + name})
        args = contract.synthetic_bootargs(len(tree_data))
        for name, data in (('kernel-memory.bin', staged), ('device-tree.bin', tree_data),
                           ('bootargs.bin', args)):
            (out / name).write_bytes(data)
        report['staged_kernel_sha256'] = contract.sha256(staged)
        report['staged_tree_sha256'] = contract.sha256(tree_data)

        support = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'
        entry_pa = contract.PHYSICAL_BASE + contract.ENTRY_VIRTUAL - contract.VIRTUAL_BASE
        execute([tools['clang'], '--target=armv8a-none-eabi', '-marm', '-mcpu=cortex-a53',
                 f'-DBOOTARGS_PHYS={contract.ARGS_PHYSICAL:#x}',
                 f'-DKERNEL_ENTRY_PHYS={entry_pa:#x}', '-c', sources[2], '-o', out / 'a32.o'])
        execute([tools['ld.lld'], '-T', support / 'a32.ld', '-o', out / 'a32.elf', out / 'a32.o'])
        execute([tools['llvm-objcopy'], '-O', 'binary', out / 'a32.elf', out / 'a32.bin'])
        (out / 'blob.S').write_text('.section .a32_blob, "a"\n.incbin "a32.bin"\n')
        for name, source in [('start', support / 'start.S'), ('blob', out / 'blob.S')]:
            execute([tools['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                     '-c', source, '-o', out / (name + '.o')])
        execute([tools['ld.lld'], '-T', support / 'link.ld', '-o', out / 'handoff.elf',
                 out / 'start.o', out / 'blob.o'])
        execute([tools['llvm-objcopy'], '-O', 'binary', out / 'handoff.elf', out / 'Image'])
        report['image_sha256'] = contract.sha256((out / 'Image').read_bytes())

        def loader(name, address):
            path = out / name
            if ',' in str(path):
                raise ValueError('Comma in QEMU loader output path')
            return f'loader,file={path},addr={address:#x},force-raw=on'

        argv = [str(inputs['qemu']), '-M',
                'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
                '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '512M',
                '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
                '-monitor', 'none', '-nic', 'none', '-no-reboot',
                '-kernel', str(out / 'Image'), '-dtb', str(inputs['dtb']),
                '-device', loader('kernel-memory.bin', contract.PHYSICAL_BASE),
                '-device', loader('device-tree.bin', contract.TREE_PHYSICAL),
                '-device', loader('bootargs.bin', contract.ARGS_PHYSICAL),
                '-d', 'in_asm,int,guest_errors,unimp', '-D', str(out / 'qemu.log')]
        if phase != 'stock':
            argv.extend(['-device', loader('module.bin', contract.MODULE_PHYSICAL)])
        report['commands'].append(argv)
        qmp_directory = tempfile.TemporaryDirectory(prefix='ahv-ios6-')
        qmp_path = Path(qmp_directory.name) / 'qmp.sock'
        argv.extend(['-qmp', f'unix:{qmp_path},server=on,wait=off'])
        qmp_socket = None
        samples = []
        with (out / 'stdout.txt').open('wb') as stdout, (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                for _ in range(100):
                    if qmp_path.exists():
                        break
                    if process.poll() is not None:
                        raise RuntimeError('QEMU exited before opening QMP')
                    time.sleep(.01)
                qmp_socket = socket.socket(socket.AF_UNIX)
                qmp_socket.settimeout(3)
                qmp_socket.connect(str(qmp_path))
                qmp_file = qmp_socket.makefile('rwb', buffering=0)
                qmp_file.readline()

                def qmp(command, arguments=None):
                    payload = {'execute': command}
                    if arguments is not None:
                        payload['arguments'] = arguments
                    qmp_file.write((json.dumps(payload) + '\n').encode())
                    while True:
                        response = json.loads(qmp_file.readline())
                        if 'return' in response:
                            return response['return']
                        if 'error' in response:
                            raise RuntimeError('QMP: ' + str(response['error']))

                qmp('qmp_capabilities')
                start_time = time.monotonic()
                deadline = time.monotonic() + timeout
                next_sample = 1
                report['stop_reason'] = 'time_bound'
                while time.monotonic() < deadline and process.poll() is None:
                    trace = out / 'qemu.log'
                    if trace.exists():
                        if trace.stat().st_size > contract.TRACE_LIMIT:
                            report['stop_reason'] = 'trace_bound'
                            break
                        decoded = trace.read_text(errors='replace')
                        if (('unsupported AArch32 system register' in decoded and
                             'Taking exception 1 [Undefined Instruction]' in decoded) or
                                'Invalid write at addr' in decoded or
                                'Invalid read at addr' in decoded):
                            report['stop_reason'] = 'first_guest_fault'
                            break
                    uart_path = out / 'uart0.txt'
                    if uart_path.exists() and b'panic(cpu' in uart_path.read_bytes():
                        report['stop_reason'] = 'stock_panic'
                        break
                    if phase in ('timer', 'platform') and time.monotonic() - start_time >= next_sample:
                        qmp('stop')
                        sample_path = out / f'adapter-state-{next_sample}.bin'
                        qmp('pmemsave', {'val': contract.MODULE_PHYSICAL, 'size': 4096,
                                        'filename': str(sample_path)})
                        register_text = qmp('human-monitor-command',
                                            {'command-line': 'info registers'})
                        (out / f'registers-{next_sample}.txt').write_text(register_text)
                        raw = sample_path.read_bytes()
                        state_address = int(report['adapter_symbols']['ios6_timer_state'], 16)
                        state = list(struct.unpack_from('<10I', raw,
                                                        state_address - contract.MODULE_VIRTUAL))
                        samples.append({'seconds': round(time.monotonic() - start_time, 3),
                                        'timer_state': state,
                                        'snapshot_sha256': contract.sha256(raw)})
                        qmp('cont')
                        next_sample += 1
                    time.sleep(.02)
                report['stopped_by_runner'] = process.poll() is None
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=5)
                if qmp_socket is not None:
                    qmp_socket.close()
                qmp_directory.cleanup()
        report['samples'] = samples
        trace = (out / 'qemu.log').read_bytes()
        uart = (out / 'uart0.txt').read_bytes()
        report.update(trace_bytes=len(trace), trace_sha256=contract.sha256(trace),
                      uart_bytes=len(uart), uart_sha256=contract.sha256(uart),
                      frontier=contract.classify_trace(trace.decode(errors='replace'),
                                                       uart.decode(errors='replace')))
        report['timer_irq_progress_proven'] = bool(
            len(samples) >= 2 and samples[-1]['timer_state'][3] > samples[0]['timer_state'][3] and
            samples[-1]['timer_state'][4] > samples[0]['timer_state'][4] and
            samples[-1]['timer_state'][5] == 0 and samples[-1]['timer_state'][6] == 1)
        report['frontier']['scheduler_progress_proven'] = bool(
            report['timer_irq_progress_proven'] and samples[-1]['timer_state'][9] > 1)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError,
            subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        report['immutable_inputs_unchanged'] = all(
            contract.sha256(inputs[name].read_bytes()) == expected
            for name, expected in report['input_sha256'].items())
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('qemu', 'kernel', 'tree', 'dtb', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--timeout', type=float, default=10)
    parser.add_argument('--phase', choices=('stock', 'console', 'timer', 'platform'), default='stock')
    options = parser.parse_args()
    result = run(options.qemu, options.kernel, options.tree, options.dtb,
                 options.out, options.timeout, options.phase)
    print(json.dumps({key: value for key, value in result.items() if key != 'commands'}, indent=2))
    sys.exit(1 if 'error' in result else 0)
