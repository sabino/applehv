"""Link original temporary probes into reserved 7E18 boot memory.

No physical execution or installation. The separate AHVBOOT trial must keep
the accepted selector profiles untouched. BSS is included as explicit zero
bytes in the flat files; the full payload is guarded before the first call.
"""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import zlib

from applehv.kernel_entry import CONTRACTS
from applehv.usb_build import SOURCE

SLOTS = {'sensor': (0xc07e8000, 0xc07f0000), 'usb': (0xc07f0000, 0xc0800000)}


def _sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def link_flat(module, output, base, limit, entry, extra=()):
    """Fail on overflow or undefined symbols; no sparse/BSS guess at load."""
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    script = output / 'module.ld'
    script.write_text(f'SECTIONS {{ . = {base:#x}; .text : {{ *(.text*) *(.rodata*) '
                      '*(.data*) *(.bss*) *(COMMON) } . = ALIGN(4); module_end = .; '
                      '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
                      f'ASSERT(module_end <= {limit:#x}, "trial module overflow")\n')
    elf = output / 'module.elf'; binary = output / 'module.bin'
    subprocess.run(['ld.lld', '-T', str(script), '--entry=' + entry,
                    str(module), *map(str, extra), '-o', str(elf)],
                   check=True, capture_output=True, text=True)
    subprocess.run(['llvm-objcopy', '-O', 'binary', str(elf), str(binary)],
                   check=True, capture_output=True, text=True)
    symbols = {}
    for line in subprocess.check_output(['llvm-nm', '-an', str(elf)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1] in 'TtRrDdBb':
            symbols[fields[2]] = int(fields[0], 16)
    size = (symbols['module_end'] - base)
    blob = binary.read_bytes()
    if not 0 < len(blob) <= size <= limit - base or symbols[entry] & 3:
        raise ValueError('Invalid flat trial size or ARM entry')
    binary.write_bytes(blob + bytes(size - len(blob)))
    record = dict(path=str(binary.resolve()), base=base, limit=limit,
                  bytes=size, sha256=_sha(binary), crc32=zlib.crc32(binary.read_bytes()),
                  symbols=symbols)
    (output / 'receipt.json').write_text(json.dumps(record, indent=2) + '\n')
    return record


def build_trial(sensor_candidate, usb_candidate, bootargs, output):
    """Use independently guarded object receipts; exact reserved layout only."""
    sensor_candidate, usb_candidate, output = map(Path, (sensor_candidate, usb_candidate, output))
    records = []
    for directory, artifact, kind in (
            (sensor_candidate, 'sensor-diagnostic.o', 'original-unpublished-sensor-object'),
            (usb_candidate, 'usb.o', 'original-unpublished-usb-object')):
        r = json.loads((directory / 'receipt.json').read_text())
        if (r['kind'] != kind or r['build'] != '7E18' or
                r['kernel_sha256'] != CONTRACTS['7E18'].kernel_sha256 or
                r['native_publication_enabled'] or r['undefined_symbols'] or
                _sha(directory / artifact) != r['artifacts'][artifact]):
            raise ValueError('Trial object receipt differs')
        records.append(r)
    if records[0].get('component') != 'diagnostic':
        raise ValueError('Only the standalone sensor diagnostic is allowed')
    args = Path(bootargs).read_bytes()
    if (len(args) != 4096 or struct.unpack_from('<III', args, 4) !=
            (0xc0000000, 0x50000000, 0x07400000) or
            struct.unpack_from('<I', args, 16)[0] != 0x50840000):
        raise ValueError('Trial memory must remain within the accepted reserved boot range')
    output.mkdir(parents=True, exist_ok=False)
    sensor = link_flat(sensor_candidate / 'sensor-diagnostic.o', output / 'sensor',
                       *SLOTS['sensor'], 'ahv_sensor_diag_open')
    definitions = {'SENSOR_' + n.upper(): sensor['symbols']['ahv_sensor_diag_' + n]
                   for n in ('open', 'probe', 'sample', 'cleanup')}
    header = output / 'trial_abi.h'
    header.write_text('/* Exact private original module entries. */\n' + ''.join(
        f'#define AHV_TRIAL_{k} {v:#x}u\n' for k, v in definitions.items()))
    obj = output / 'native_trial.o'
    subprocess.run(['clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
        '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
        '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-fno-unwind-tables',
        '-Os', '-Wall', '-Wextra', '-Werror', '-I', str(output), '-c',
        str(SOURCE / 'native_trial.c'), '-o', str(obj)],
        check=True, capture_output=True, text=True)
    usb = link_flat(usb_candidate / 'usb.o', output / 'usb', *SLOTS['usb'],
                   'ahv_hardware_trial_run', (obj,))
    plan = dict(version=1, build='7E18', kernel_sha256=CONTRACTS['7E18'].kernel_sha256,
                sensor=sensor, usb=usb, timed_watchdog=False, publication=False,
                completion_reboot=False, hardware_executed=False)
    validate_plan(plan)
    (output / 'plan.json').write_text(json.dumps(plan, indent=2) + '\n')
    return plan


def validate_plan(plan):
    if (set(plan) != {'version', 'build', 'kernel_sha256', 'sensor', 'usb',
            'timed_watchdog', 'publication', 'completion_reboot', 'hardware_executed'} or
            type(plan['version']) is not int or plan['version'] != 1 or
            plan['build'] != '7E18' or plan['kernel_sha256'] != CONTRACTS['7E18'].kernel_sha256 or
            plan['timed_watchdog'] is not False or plan['publication'] is not False or
            plan['completion_reboot'] is not False or plan['hardware_executed'] is not False):
        raise ValueError('Unreviewed hardware trial plan')
    for name, (base, limit) in SLOTS.items():
        r = plan[name]; path = Path(r['path'])
        if (set(r) != {'path', 'base', 'limit', 'bytes', 'sha256', 'crc32', 'symbols'} or
                any(type(r[k]) is not int for k in ('base', 'limit', 'bytes', 'crc32')) or
                r['base'] != base or r['limit'] != limit or not 0 < r['bytes'] <= limit - base or
                path.is_symlink() or path.stat().st_size != r['bytes'] or
                _sha(path) != r['sha256'] or zlib.crc32(path.read_bytes()) != r['crc32']):
            raise ValueError('Hardware trial payload differs: ' + name)
        for entry, value in r['symbols'].items():
            if type(value) is not int or not base <= value <= base + r['bytes']:
                raise ValueError('Trial symbol is outside its module: ' + entry)
    for entry in ('ahv_hardware_trial_run', 'ahv_hardware_trial_cleanup'):
        value = plan['usb']['symbols'].get(entry, 0)
        if value & 3 or not SLOTS['usb'][0] <= value < SLOTS['usb'][1]:
            raise ValueError('Hardware trial needs both ARM lifecycle entries')
    return plan


def input_header(plan):
    p = validate_plan(plan)
    lines = ['/* Guard both complete, zero-initialized payloads before first call. */']
    for name in SLOTS:
        r = p[name]
        for field in ('base', 'bytes', 'crc32'):
            lines.append(f'#define AHV_TRIAL_{name.upper()}_{field.upper()} {r[field]:#x}u')
    for name in ('run', 'cleanup'):
        value = p['usb']['symbols']['ahv_hardware_trial_' + name]
        lines.append(f'#define AHV_HARDWARE_TRIAL_{name.upper()} {value:#x}u')
    return '\n'.join(lines) + '\n'
