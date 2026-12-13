#!/usr/bin/env python3
"""Bounded exact-build entry diagnostic on the incomplete PinePhone QEMU machine.

Inputs remain private. The original kernel is not patched, and a successful
entry diagnostic is not a native iPhone OS boot.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.firmware import inspect_macho  # noqa: E402
from applehv.device_tree import cpu_frequencies, parse_apple_tree  # noqa: E402
from applehv.kernel_entry import CONTRACTS, select_contract  # noqa: E402

SOURCE = ROOT / 'platform/baremetal/pinephone-kernel-entry'
A32_SUPPORT = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'
VIRT_BASE = 0xc0000000
PHYS_BASE = 0x50000000
ENTRY_VA = 0xc00607ec
ENTRY_PA = PHYS_BASE + ENTRY_VA - VIRT_BASE
QEMU_DTB_PA = 0x48000000
QEMU_RAM_END = 0x60000000
DEFAULT_CONTRACT = CONTRACTS['4A102']
KERNEL_SHA256 = DEFAULT_CONTRACT.kernel_sha256
BOOTARGS_REFERENCE = (0x00040001, 0xc0000000, 0x08000000,
                      0x07400000, 0x08670000)
TRACE_LIMIT = 8 * 1024 * 1024


def digest(data):
    return hashlib.sha256(data).hexdigest()


def align_up(value, alignment):
    return (value + alignment - 1) & -alignment


def stage_segments(binary, commands, contract=DEFAULT_CONTRACT):
    """Place bounded 32-bit Mach-O segments at offsets from the virtual base."""
    segments = [item for item in commands if item['command'] == 1 and
                item['name'] != '__PAGEZERO']
    if not segments:
        raise ValueError('No loadable segments')
    ranges = []
    for segment in segments:
        start = segment['vmaddr'] - VIRT_BASE
        size = segment['vmsize']
        fileoff, filesize = segment['fileoff'], segment['filesize']
        if (start < 0 or size < filesize or start + size > contract.max_staged_bytes or
                fileoff < 0 or fileoff + filesize > len(binary)):
            raise ValueError('Segment exceeds the reviewed entry layout')
        if size and any(start < high and start + size > low for low, high in ranges):
            raise ValueError('Overlapping Mach-O segments')
        if size:
            ranges.append((start, start + size))
    if not ranges:
        raise ValueError('No nonempty loadable segments')
    end = max(high for _, high in ranges)
    if end > contract.max_staged_bytes:
        raise ValueError('Kernel overlaps the reviewed device-tree placement')
    staged = bytearray(end)
    for segment in segments:
        start = segment['vmaddr'] - VIRT_BASE
        staged[start:start + segment['filesize']] = binary[
            segment['fileoff']:segment['fileoff'] + segment['filesize']]
    entry_offset = contract.entry_virtual - VIRT_BASE
    if (not any(s['vmaddr'] <= contract.entry_virtual and
                contract.entry_virtual + 4 <= s['vmaddr'] + s['filesize']
                for s in segments) or
            staged[entry_offset:entry_offset + 4] == b'\0' * 4):
        raise ValueError('Kernel entry is absent from loadable bytes')
    return bytes(staged)


def relocate_bootargs(reference, dtree_length, kernel_size,
                      contract=DEFAULT_CONTRACT):
    if len(reference) != 4096 or struct.unpack_from('<5I', reference) != BOOTARGS_REFERENCE:
        raise ValueError('Reference boot arguments do not match the captured handoff')
    if not (0 < dtree_length <= 1024 * 1024):
        raise ValueError('Device-tree length is outside the diagnostic bound')
    if not 0 < kernel_size <= contract.max_staged_bytes:
        raise ValueError('Kernel size is outside the reviewed contract')
    dtree_phys = PHYS_BASE + align_up(kernel_size, 0x4000)
    bootargs_phys = align_up(dtree_phys + dtree_length, 0x4000)
    table_phys = align_up(bootargs_phys + len(reference), 0x4000)
    if table_phys + contract.table_bytes > PHYS_BASE + BOOTARGS_REFERENCE[3]:
        raise ValueError('Diagnostic layout exceeds boot-argument memory span')
    if (PHYS_BASE <= QEMU_DTB_PA < PHYS_BASE + BOOTARGS_REFERENCE[3] or
            PHYS_BASE + BOOTARGS_REFERENCE[3] > QEMU_RAM_END):
        raise ValueError('Apple memory span overlaps the QEMU DTB or RAM end')
    args = bytearray(reference)
    struct.pack_into('<H', args, 0x02, contract.bootargs_version)
    struct.pack_into('<I', args, 0x08, PHYS_BASE)
    struct.pack_into('<I', args, 0x10, table_phys)
    struct.pack_into('<I', args, 0x14,
                     PHYS_BASE + (0x0fe00000 - 0x08000000))
    struct.pack_into('<I', args, 0x30, VIRT_BASE + dtree_phys - PHYS_BASE)
    struct.pack_into('<I', args, 0x34, dtree_length)
    return bytes(args), dtree_phys, bootargs_phys, table_phys


def image_valid(image):
    if len(image) < 64:
        return False
    offset, size, flags = struct.unpack_from('<QQQ', image, 8)
    return (image[56:60] == b'ARM\x64' and offset == 0x80000 and
            size == len(image) and flags == 8)


def classify_trace(trace, contract=DEFAULT_CONTRACT):
    entry_phys = PHYS_BASE + contract.entry_virtual - VIRT_BASE
    entry_at = trace.find(f'\n{entry_phys:#x}:')
    arm_init_at = trace.find(f'\n{contract.arm_init_virtual:#x}:', entry_at + 1)
    entry = entry_at >= 0
    arm_init = entry and arm_init_at > entry_at
    unsupported_at = trace.find(
        'unsupported AArch32 system register cp:15 opc1:0 crn:15 crm:2 opc2:4')
    ppmr_at = trace.find(f'{contract.ppmr_read_virtual:#x}:', unsupported_at + 1)
    undefined_at = trace.find('Taking exception 1 [Undefined Instruction]',
                              ppmr_at + 1)
    ppmr_undefined = (unsupported_at >= 0 and ppmr_at > unsupported_at and
                      undefined_at > ppmr_at and undefined_at - ppmr_at < 1000)
    abort = re.search(r'DFSR 0x([0-9a-f]+) DFAR 0x([0-9a-f]+)', trace)
    vm_at = trace.find(f'\n{contract.arm_vm_init_virtual:#x}:', arm_init_at + 1)
    return {'entry_executed': entry, 'arm_init_executed': arm_init,
            'arm_vm_init_executed': arm_init and vm_at > arm_init_at,
            'ppmr_undefined': ppmr_undefined,
            'data_abort': {'dfsr': '0x' + abort[1], 'dfar': '0x' + abort[2]}
                          if abort else None}


def run(qemu, kernel, reference_bootargs, device_tree, pinephone_dtb, out,
        timeout=10, build=None):
    qemu = qemu.resolve(strict=True)
    kernel = kernel.resolve(strict=True)
    reference_bootargs = reference_bootargs.resolve(strict=True)
    device_tree = device_tree.resolve(strict=True)
    pinephone_dtb = pinephone_dtb.resolve(strict=True)
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    source_files = [ROOT / 'applehv/kernel_entry.py',
                    SOURCE / 'a32.S', A32_SUPPORT / 'start.S',
                    A32_SUPPORT / 'a32.ld', A32_SUPPORT / 'link.ld',
                    Path(__file__).resolve()]
    report = {'schema_version': 1, 'diagnostic_passed': False,
              'kernel_booted': False, 'iphone_os_booted': False,
              'native_port_ready': False, 'physical_pinephone_executed': False,
              'apple_kernel_input_sha256': digest(kernel.read_bytes()),
              'reference_bootargs_sha256': digest(reference_bootargs.read_bytes()),
              'device_tree_sha256': digest(device_tree.read_bytes()),
              'pinephone_dtb_sha256': digest(pinephone_dtb.read_bytes()),
              'qemu_sha256': digest(qemu.read_bytes()),
              'source_sha256': {str(path.relative_to(ROOT)): digest(path.read_bytes())
                                for path in source_files}, 'commands': []}
    try:
        contract = select_contract(report['apple_kernel_input_sha256'], build)
        entry_phys = PHYS_BASE + contract.entry_virtual - VIRT_BASE
        report.update(build=contract.build, os_version=contract.os_version,
                      bootargs_version=contract.bootargs_version,
                      initial_table_bytes=contract.table_bytes,
                      stock_iboot_handoff_captured=contract.build == '4A102',
                      kernel_modified=False, storage_attached=False)
        info = inspect_macho(kernel)
        states = [s for c in info['commands'] if c['command'] in (4, 5)
                  for s in c['states'] if s.get('decoded')]
        if (info['cpu_type'] != 12 or info['cpu_subtype'] != 6 or
                not any(s['registers']['pc'] == contract.entry_virtual for s in states)):
            raise ValueError('Mach-O entry differs from the reviewed contract')
        staged = stage_segments(kernel.read_bytes(), info['commands'], contract)
        tree_root = parse_apple_tree(device_tree.read_bytes())
        report['apple_tree_nodes'] = sum(1 for _ in tree_root.walk())
        report['apple_cpu_frequencies_hz'] = cpu_frequencies(tree_root)
        report['apple_tree_timebase_populated'] = (
            report['apple_cpu_frequencies_hz'].get('timebase-frequency', 0) > 0)
        args, dt_phys, args_phys, table_phys = relocate_bootargs(
            reference_bootargs.read_bytes(), device_tree.stat().st_size,
            len(staged), contract)
        kernel_stage = out / 'kernel-memory.bin'
        args_stage = out / 'bootargs-relocated.bin'
        tree_stage = out / 'device-tree.bin'
        kernel_stage.write_bytes(staged)
        args_stage.write_bytes(args)
        tree_stage.write_bytes(device_tree.read_bytes())
        report.update(staged_kernel_sha256=digest(staged),
                      staged_kernel_bytes=len(staged),
                      relocated_bootargs_sha256=digest(args),
                      kernel_phys_base=f'{PHYS_BASE:#x}',
                      kernel_entry_phys=f'{entry_phys:#x}',
                      device_tree_phys=f'{dt_phys:#x}',
                      bootargs_phys=f'{args_phys:#x}',
                      table_phys=f'{table_phys:#x}')
        tools = {name: shutil.which(name) for name in
                 ('clang', 'ld.lld', 'llvm-objcopy')}
        if not all(tools.values()):
            raise RuntimeError('clang, ld.lld and llvm-objcopy are required')

        def command(argv):
            report['commands'].append([str(item) for item in argv])
            subprocess.run(argv, cwd=out, check=True, capture_output=True, text=True)

        command([tools['clang'], '--target=armv8a-none-eabi', '-marm',
                 '-mcpu=cortex-a53', f'-DBOOTARGS_PHYS={args_phys:#x}',
                 f'-DKERNEL_ENTRY_PHYS={entry_phys:#x}',
                 '-c', SOURCE / 'a32.S', '-o', out / 'a32.o'])
        command([tools['ld.lld'], '-T', A32_SUPPORT / 'a32.ld',
                 '-o', out / 'a32.elf', out / 'a32.o'])
        command([tools['llvm-objcopy'], '-O', 'binary', out / 'a32.elf',
                 out / 'a32.bin'])
        (out / 'blob.S').write_text('.section .a32_blob, "a"\n'
                                    '.incbin "a32.bin"\n')
        for name, source in (('start', A32_SUPPORT / 'start.S'),
                             ('blob', out / 'blob.S')):
            command([tools['clang'], '--target=aarch64-none-elf',
                     '-mcpu=cortex-a53', '-c', source,
                     '-o', out / (name + '.o')])
        command([tools['ld.lld'], '-T', A32_SUPPORT / 'link.ld',
                 '-o', out / 'handoff.elf', out / 'start.o', out / 'blob.o'])
        image = out / 'Image'
        command([tools['llvm-objcopy'], '-O', 'binary', out / 'handoff.elf', image])
        image_bytes = image.read_bytes()
        if not image_valid(image_bytes):
            raise ValueError('Invalid ARM64 Image wrapper')
        report['image_sha256'] = digest(image_bytes)

        def loader(path, address):
            if ',' in str(path):
                raise ValueError('Comma in loader path is unsupported')
            return f'loader,file={path},addr={address:#x},force-raw=on'

        argv = [str(qemu), '-M',
                'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
                '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '512M',
                '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
                '-monitor', 'none', '-nic', 'none', '-no-reboot',
                '-kernel', str(image), '-dtb', str(pinephone_dtb),
                '-device', loader(kernel_stage, PHYS_BASE),
                '-device', loader(tree_stage, dt_phys),
                '-device', loader(args_stage, args_phys),
                '-d', 'in_asm,int,guest_errors,unimp',
                '-D', str(out / 'qemu.log')]
        report['commands'].append(argv)
        with (out / 'stdout.txt').open('wb') as stdout, (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                deadline = time.monotonic() + timeout
                while time.monotonic() < deadline and process.poll() is None:
                    trace_path = out / 'qemu.log'
                    if trace_path.exists():
                        if trace_path.stat().st_size > TRACE_LIMIT:
                            raise RuntimeError('QEMU trace exceeded 8 MiB bound')
                        trace = trace_path.read_text(errors='replace')
                        if 'DFSR 0x' in trace:
                            break
                    time.sleep(.02)
                report['stopped_by_runner'] = process.poll() is None
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=5)
        trace_bytes = (out / 'qemu.log').read_bytes()
        report['trace_sha256'] = digest(trace_bytes)
        report['trace_bytes'] = len(trace_bytes)
        report['frontier'] = classify_trace(trace_bytes.decode(errors='replace'), contract)
        report['immutable_inputs_unchanged'] = all(
            digest(path.read_bytes()) == report[field] for path, field in (
                (kernel, 'apple_kernel_input_sha256'),
                (reference_bootargs, 'reference_bootargs_sha256'),
                (device_tree, 'device_tree_sha256')))
        report['diagnostic_passed'] = (report['stopped_by_runner'] and
                                       report['immutable_inputs_unchanged'] and
                                       report['frontier']['entry_executed'] and
                                       report['frontier']['arm_init_executed'])
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError,
            subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--kernel', type=Path, required=True)
    parser.add_argument('--reference-bootargs', type=Path, required=True)
    parser.add_argument('--device-tree', type=Path, required=True)
    parser.add_argument('--pinephone-dtb', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--build', choices=tuple(CONTRACTS),
                        help='require this exact build in addition to its content hash')
    options = parser.parse_args()
    result = run(options.qemu, options.kernel, options.reference_bootargs,
                 options.device_tree, options.pinephone_dtb, options.out,
                 build=options.build)
    print(json.dumps({k: v for k, v in result.items() if k != 'commands'}, indent=2))
    sys.exit(0 if result['diagnostic_passed'] else 1)
