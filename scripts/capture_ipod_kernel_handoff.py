#!/usr/bin/env python3
"""Capture the exact 4A102 iPod iBoot-to-kernel state from a mutable NAND work copy.

This reads private firmware inputs and stops at the kernel's first instruction.
QEMU may update the supplied NAND work directory; preserve a separate baseline.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.device_tree import cpu_frequencies, parse_apple_tree  # noqa: E402

ENTRY = 0x080607ec
BOOTARGS = 0x0866c000
DEVICE_TREE_PHYS = 0x08664000
DEVICE_TREE_VIRT = 0xc0664000
DEVICE_TREE_LENGTH = 0x7d28
EXPECTED_FIELDS = (0x00040001, 0xc0000000, 0x08000000,
                   0x07400000, 0x08670000)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def parse_gdb(output, bootargs):
    if f'Breakpoint 1, 0x{ENTRY:08x}' not in output:
        raise ValueError('Kernel entry breakpoint was not reached')
    registers = {}
    for name in ('r0', 'pc', 'cpsr', 'TTBR0', 'TTBR1', 'TTBCR', 'SCTLR', 'DACR'):
        match = re.search(rf'^{name}\s+0x([0-9a-f]+)\b', output, re.M)
        if not match:
            raise ValueError(f'Missing {name} at kernel entry')
        registers[name] = int(match[1], 16)
    if (registers['r0'] != BOOTARGS or registers['pc'] != ENTRY or
            registers['cpsr'] != 0x1d3):
        raise ValueError('Kernel entry register contract changed')
    if len(bootargs) != 4096:
        raise ValueError('Boot-argument capture size changed')
    fields = struct.unpack_from('<5I', bootargs)
    if fields != EXPECTED_FIELDS:
        raise ValueError('Boot-argument entry fields changed')
    return {'registers': {name: f'{value:#x}' for name, value in registers.items()},
            'bootargs_fields': {name: f'{value:#x}' for name, value in
                                zip(('revision_version', 'virt_base', 'phys_base',
                                     'mem_size', 'table_phys'), fields)},
            'device_tree_virtual': f'{struct.unpack_from("<I", bootargs, 0x30)[0]:#x}',
            'device_tree_length': struct.unpack_from('<I', bootargs, 0x34)[0]}


def validate_live_tree(bootargs, tree):
    if len(bootargs) != 4096:
        raise ValueError('Boot-argument capture size changed')
    virtual, size = struct.unpack_from('<2I', bootargs, 0x30)
    if (virtual != DEVICE_TREE_VIRT or size != DEVICE_TREE_LENGTH or
            len(tree) != size):
        raise ValueError('Live device-tree capture differs from reviewed handoff')
    physical = EXPECTED_FIELDS[2] + virtual - EXPECTED_FIELDS[1]
    if physical != DEVICE_TREE_PHYS:
        raise ValueError('Live device-tree address does not match boot mapping')
    root = parse_apple_tree(tree)
    frequencies = cpu_frequencies(root)
    if frequencies.get('timebase-frequency', 0) == 0:
        raise ValueError('Live device tree has no populated CPU timebase')
    return {'device_tree_physical': f'{physical:#x}',
            'device_tree_sha256': hashlib.sha256(tree).hexdigest(),
            'device_tree_nodes': sum(1 for _ in root.walk()),
            'cpu_frequencies_hz': frequencies}


def run(qemu, bootrom, iboot, nand, nor, out, timeout=75):
    qemu, bootrom, iboot, nand, nor = (
        path.resolve(strict=True) for path in (qemu, bootrom, iboot, nand, nor))
    if not nand.is_dir():
        raise ValueError('NAND work copy must be a directory')
    if any(',' in str(path) for path in (bootrom, iboot, nand, nor)):
        raise ValueError('Comma in QEMU machine input path is unsupported')
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'kernel_entry_breakpoint_reached': False,
              'source_file': 'scripts/capture_ipod_kernel_handoff.py',
              'source_sha256': digest(Path(__file__).resolve()),
              'qemu_sha256': digest(qemu), 'bootrom_sha256': digest(bootrom),
              'iboot_sha256': digest(iboot), 'nor_sha256': digest(nor),
              'nand_work_copy': str(nand), 'nand_mutation_possible': True}
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    script = out / 'gdb.cmd'
    script.write_text('\n'.join([
        'set pagination off', 'set confirm off', 'set architecture arm',
        f'target remote 127.0.0.1:{port}',
        f'hbreak *{ENTRY:#x}', 'continue', 'info registers',
        f'dump binary memory {out / "bootargs.bin"} {BOOTARGS:#x} {BOOTARGS+4096:#x}',
        f'dump binary memory {out / "device-tree-live.bin"} '
        f'{DEVICE_TREE_PHYS:#x} {DEVICE_TREE_PHYS+DEVICE_TREE_LENGTH:#x}',
        'monitor quit', 'quit', '']))
    args = [str(qemu), '-M',
            f'iPod-Touch,bootrom={bootrom},iboot={iboot},nand={nand},'
            'sysic-epoch=3,usb-cable=on',
            '-accel', 'tcg', '-cpu', 'max', '-m', '1G',
            '-serial', 'file:' + str(out / 'serial.log'),
            '-monitor', 'none', '-nic', 'none', '-display', 'none', '-no-reboot',
            '-drive', f'if=pflash,format=raw,file={nor},snapshot=on',
            '-S', '-gdb', f'tcp:127.0.0.1:{port}']
    report['command'] = args
    try:
        with (out / 'qemu.stdout').open('wb') as stdout, (out / 'qemu.stderr').open('wb') as stderr:
            process = subprocess.Popen(args, cwd=out, stdout=stdout, stderr=stderr)
            try:
                deadline = time.monotonic() + 10
                while True:
                    with socket.socket() as probe:
                        if probe.connect_ex(('127.0.0.1', port)) == 0:
                            break
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError('QEMU did not open its GDB endpoint')
                    time.sleep(.02)
                with (out / 'gdb.stdout').open('wb') as output, (out / 'gdb.stderr').open('wb') as errors:
                    gdb = subprocess.run(['gdb', '-q', '-batch', '-x', str(script)],
                                         cwd=out, stdout=output, stderr=errors,
                                         timeout=timeout)
                report['gdb_exit_code'] = gdb.returncode
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=5)
                report['qemu_exit_code'] = process.returncode
        if report.get('gdb_exit_code') != 0:
            raise RuntimeError('GDB capture failed')
        if report.get('qemu_exit_code') != 0:
            raise RuntimeError('QEMU did not exit cleanly from the GDB monitor')
        captured = (out / 'bootargs.bin').read_bytes()
        report.update(parse_gdb((out / 'gdb.stdout').read_text(), captured))
        report.update(validate_live_tree(
            captured, (out / 'device-tree-live.bin').read_bytes()))
        report['bootargs_sha256'] = digest(out / 'bootargs.bin')
        report['kernel_entry_breakpoint_reached'] = True
        report['passed'] = True
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report['error'] = str(error)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--bootrom', type=Path, required=True)
    parser.add_argument('--iboot', type=Path, required=True)
    parser.add_argument('--nand', type=Path, required=True)
    parser.add_argument('--nor', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    options = parser.parse_args()
    result = run(options.qemu, options.bootrom, options.iboot,
                 options.nand, options.nor, options.out)
    print(json.dumps({k: v for k, v in result.items() if k != 'command'}, indent=2))
    sys.exit(0 if result['passed'] else 1)
