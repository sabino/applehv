"""Exact 10B500 QEMU entry geometry and conservative evidence classification.

This module is separate from the accepted PinePhone profiles. Boot arguments
are original synthetic input, not a claim that an iBoot handoff was captured.
Firmware bytes and diagnostic work copies must remain in ignored work/.
"""
import hashlib
import re
import struct

from applehv.device_tree import parse_apple_tree, remove_apple_property_bytes

BUILD = '10B500'
KERNEL_SHA256 = 'ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78'
TREE_SHA256 = '6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad'
VIRTUAL_BASE = 0x80000000
PHYSICAL_BASE = 0x50000000
ENTRY_VIRTUAL = 0x80086084
ARM_INIT_VIRTUAL = 0x802b9768
ARM_VM_INIT_VIRTUAL = 0x8007ec5c
MAX_KERNEL_BYTES = 0x00c00000
TREE_PHYSICAL = 0x50c00000
ARGS_PHYSICAL = 0x50d00000
TABLE_PHYSICAL = 0x51200000
TABLE_BYTES = 0xa000  # Measured entry clear loop: 0x2800 32-bit entries.
MODULE_VIRTUAL = 0x81000000
MODULE_PHYSICAL = 0x51000000
MODULE_BYTES = 0x10000
CONSOLE_CODE_VIRTUAL = 0x8027c0b4
CONSOLE_CODE_BYTES = 0x274  # _serial_init footprint ends at low-level TX.
TIMER_CODE_VIRTUAL = 0x8027b21c
TIMER_CODE_BYTES = 0x310
TIMER_DATA_VIRTUAL = MODULE_VIRTUAL + 0x100
TIMER_BINDINGS = {'xnu_io_map': 0x8008874d, 'xnu_timebase_install': 0x800885a9,
                  'xnu_irq_install': 0x8008855d, 'xnu_clock_interrupt': 0x8008b4ad}
MEMORY_BYTES = 0x0e000000
QEMU_RAM_END = 0x60000000
TRACE_LIMIT = 8 * 1024 * 1024
FREE_SPACE_MINIMUM = 100_000_000_000
CONSOLE_BINDINGS = {
    'xnu_io_map': 0x8008874d,
    'serial_init': (0x8027c0b4, False, 'ios6_serial_init'),
    'uart_putc': (0x8027c328, False, 'ios6_serial_putc'),
    'uart_getc': (0x8027c374, False, 'ios6_serial_getc'),
}


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def omit_archived_blank_nvram_proxy(data):
    """Omit only the exact archived zero NVRAM placeholder in a work tree.

    Stock 10B500 copies this chosen property, then parses its partition lengths.
    A zero length never advances the parser. This board has no Apple proxy to
    advertise: use the stock absent-property branch, preserving options and
    every unrelated raw record rather than claiming a working NVRAM service.
    """
    if sha256(data) != TREE_SHA256:
        raise ValueError('Only the preserved 10B500 tree may omit its blank proxy')
    root = parse_apple_tree(data)
    if root.property('name') != b'device-tree\0':
        raise ValueError('Unexpected root name for the archived NVRAM proxy')
    chosen = [node for node in root.children if node.property('name') == b'chosen\0']
    options = [node for node in root.children if node.property('name') == b'options\0']
    if len(chosen) != 1 or len(options) != 1:
        raise ValueError('Exactly one chosen and preserved options node are required')
    try:
        proxy = chosen[0].property('nvram-proxy-data')
    except KeyError as error:
        raise ValueError('Archived NVRAM proxy is absent') from error
    if proxy != bytes(8192):
        raise ValueError('Archived NVRAM proxy must be exactly 8192 zero bytes')
    return remove_apple_property_bytes(data, ('device-tree', 'chosen'), 'nvram-proxy-data')


def stage_kernel(binary, info, *, enforce_hash=True):
    """Stage every file-backed segment, rejecting ambiguous or escaped ranges."""
    if enforce_hash and sha256(binary) != KERNEL_SHA256:
        raise ValueError('Only the preserved iPhone2,1 10B500 kernel is supported')
    if (info['cpu_type'], info['cpu_subtype']) != (12, 9):
        raise ValueError('Expected ARMv7 Mach-O CPU type/subtype')
    states = [state for command in info['commands']
              if command['command'] in (4, 5)
              for state in command.get('states', []) if state.get('decoded')]
    if not any(state['registers']['pc'] == ENTRY_VIRTUAL for state in states):
        raise ValueError('Unexpected Mach-O entry')
    segments = [command for command in info['commands']
                if command['command'] == 1 and command['name'] != '__PAGEZERO']
    ranges = []
    for segment in segments:
        start = segment['vmaddr'] - VIRTUAL_BASE
        size, offset, stored = (segment[key] for key in
                                ('vmsize', 'fileoff', 'filesize'))
        if (start < 0 or stored < 0 or offset < 0 or size < stored or
                start + size > MAX_KERNEL_BYTES or offset + stored > len(binary)):
            raise ValueError('Kernel segment exceeds the reviewed entry layout')
        if size and any(start < high and start + size > low for low, high in ranges):
            raise ValueError('Overlapping Mach-O segments')
        if size:
            ranges.append((start, start + size))
    if not ranges:
        raise ValueError('No nonempty loadable segments')
    if not any(segment['vmaddr'] <= ENTRY_VIRTUAL and
               ENTRY_VIRTUAL + 4 <= segment['vmaddr'] + segment['filesize']
               for segment in segments):
        raise ValueError('Entry has no file-backed bytes')
    result = bytearray(max(high for _, high in ranges))
    for segment in segments:
        start = segment['vmaddr'] - VIRTUAL_BASE
        result[start:start + segment['filesize']] = binary[
            segment['fileoff']:segment['fileoff'] + segment['filesize']]
    return bytes(result)


def synthetic_bootargs(tree_bytes, command_line='-v serial=3 debug=0x8'):
    """Use measured 10B500 field consumers and its required version 5.

    The initial entry consumes offsets 4/8/12/16; PE_init_platform consumes
    0x14..0x34. A stock 10B500 iBoot handoff has not been captured. There is no
    root, writable storage, authentic device identity, or activation input.
    """
    command = command_line.encode('ascii')
    if not 0 < tree_bytes <= 1024 * 1024 or len(command) >= 256 or b'\0' in command:
        raise ValueError('Invalid diagnostic tree size or command line')
    if (TABLE_PHYSICAL & 0x3fff or TABLE_PHYSICAL + TABLE_BYTES >
            PHYSICAL_BASE + MEMORY_BYTES or PHYSICAL_BASE + MEMORY_BYTES > QEMU_RAM_END):
        raise ValueError('Initial translation tables escape QEMU RAM')
    args = bytearray(4096)
    struct.pack_into('<HH4I', args, 0, 1, 5, VIRTUAL_BASE, PHYSICAL_BASE,
                     MEMORY_BYTES, TABLE_PHYSICAL)
    # Reserved inert framebuffer memory; no display is attached or claimed.
    struct.pack_into('<6I', args, 0x14, 0x5f000000, 0, 1280, 480, 320, 32)
    struct.pack_into('<3I', args, 0x2c, 0, VIRTUAL_BASE + TREE_PHYSICAL - PHYSICAL_BASE,
                     tree_bytes)
    args[0x38:0x38 + len(command)] = command
    return bytes(args)


def classify_trace(trace, uart=''):
    """Separate decoded blocks, exception evidence and authentic UART output."""
    aborts = [{'dfsr': '0x' + m[1], 'dfar': '0x' + m[2]}
              for m in re.finditer(r'DFSR 0x([0-9a-f]+) DFAR 0x([0-9a-f]+)', trace)]
    unsupported = list(dict.fromkeys(re.findall(
        r'unsupported AArch32 system register ([^\n]+)', trace)))
    exceptions = list(dict.fromkeys(re.findall(r'Taking exception ([^\n]+)', trace)))
    decoded = {name: bool(re.search(rf'^0x{address:x}:', trace, re.MULTILINE))
               for name, address in {
                   'physical_entry': PHYSICAL_BASE + ENTRY_VIRTUAL - VIRTUAL_BASE,
                   'arm_init': ARM_INIT_VIRTUAL,
                   'arm_vm_init': ARM_VM_INIT_VIRTUAL}.items()}
    # A panic prints the authentic kernel version too. That is not the normal
    # startup banner: only accept a standalone version line before stock panic.
    panic = re.search(r'^[\r\t ]*panic\(cpu\b', uart, re.MULTILINE)
    startup = uart[:panic.start()] if panic else uart
    panic_output = uart[panic.start():] if panic else ''
    version = r'Darwin Kernel Version 13\.0\.0:.*xnu-2107\.7\.55\.2\.2'
    return {'decoded_blocks': decoded, 'unsupported_system_registers': unsupported,
            'exceptions': exceptions, 'data_aborts': aborts,
            'authentic_darwin_banner': bool(re.search(
                r'^[\r\t ]*' + version, startup, re.MULTILINE)),
            'kernel_version_in_panic_metadata': bool(re.search(
                r'^[\r\t ]*Kernel version: ' + version, panic_output, re.MULTILINE)),
            'launchd_observed': False, 'scheduler_progress_proven': False}


def console_veneers(staged, symbols, code):
    """Bind measured serial entry points in a private exact-build RAM copy.

    The original input must have passed stage_kernel's whole-file hash guard.
    There are no userland, code-signing, activation or crypto changes.
    """
    result = bytearray(staged)
    changes = []
    if len(staged) < 0x002dc208:
        raise ValueError('Console bindings escape staged kernel')
    if (symbols['ios6_console_entry'] != CONSOLE_CODE_VIRTUAL or
            not 0 < len(code) <= CONSOLE_CODE_BYTES):
        raise ValueError('Console code exceeds the replaced serial-init footprint')
    code_offset = CONSOLE_CODE_VIRTUAL - VIRTUAL_BASE
    changes.append({'binding': 'serial_init_inline_adapter',
                    'address': hex(CONSOLE_CODE_VIRTUAL), 'length': len(code),
                    'original_sha256': sha256(result[code_offset:code_offset + len(code)]),
                    'replacement_sha256': sha256(code)})
    result[code_offset:code_offset + len(code)] = code
    for name, binding in CONSOLE_BINDINGS.items():
        if name in ('xnu_io_map', 'serial_init'):
            continue
        address, thumb, target_name = binding
        target = symbols[target_name] | 1
        if not CONSOLE_CODE_VIRTUAL <= (target & ~1) < CONSOLE_CODE_VIRTUAL + len(code):
            raise ValueError('Serial adapter target escapes its executable footprint')
        replacement = (bytes.fromhex('004b1847') if thumb else
                       struct.pack('<I', 0xe51ff004)) + struct.pack('<I', target)
        offset = address - VIRTUAL_BASE
        if offset < 0 or offset + 8 > len(result):
            raise ValueError('Serial binding escapes staged kernel')
        changes.append({'binding': name, 'address': hex(address),
                        'length': len(replacement),
                        'original_sha256': sha256(result[offset:offset + 8]),
                        'replacement_sha256': sha256(replacement),
                        'target': hex(target)})
        result[offset:offset + 8] = replacement
    for offset in (0, 8):
        address = 0x802dc1fc + offset
        target = symbols['ios6_console_putc'] | 1
        if not CONSOLE_CODE_VIRTUAL <= (target & ~1) < CONSOLE_CODE_VIRTUAL + len(code):
            raise ValueError('Console callback escapes its executable footprint')
        replacement = struct.pack('<I', target)
        file_offset = address - VIRTUAL_BASE
        changes.append({'binding': 'console_putchar', 'address': hex(address),
                        'length': len(replacement),
                        'original_sha256': sha256(result[file_offset:file_offset + 4]),
                        'replacement_sha256': sha256(replacement)})
        result[file_offset:file_offset + 4] = replacement
    return bytes(result), changes


def timer_adapter(staged, symbols, code):
    if (symbols['ios6_timer_entry'] != TIMER_CODE_VIRTUAL or
            not 0 < len(code) <= TIMER_CODE_BYTES):
        raise ValueError('Timer code exceeds the replaced platform-init footprint')
    offset = TIMER_CODE_VIRTUAL - VIRTUAL_BASE
    if offset < 0 or offset + len(code) > len(staged):
        raise ValueError('Timer binding escapes staged kernel')
    changes = [{'binding': 'platform_interrupts_inline_adapter',
                'address': hex(TIMER_CODE_VIRTUAL), 'length': len(code),
                'original_sha256': sha256(staged[offset:offset + len(code)]),
                'replacement_sha256': sha256(code)}]
    return staged[:offset] + code + staged[offset + len(code):], changes
