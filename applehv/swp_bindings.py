"""Validate and emit original SWP adapter ABI data, never firmware patches."""
import hashlib
import re

from .kernel_entry import select_contract

POLICY = 'user-arm-swp-a53-bounded-atomic'
SYMBOLS = {'current_thread': '_current_thread', 'copyin': '_copyin',
           'stock_undef': '_sleh_undef', 'stock_abort': '_sleh_abort'}
FRAME = {'bytes': 80, 'register_count': 15, 'register_stride': 4,
         'pc_offset': 60, 'cpsr_offset': 64, 'dfsr_offset': 68,
         'dfar_offset': 72, 'spare_offset': 76}
ENTRY = {'instruction_state': 'arm', 'saved_argument': 'r0',
         'preserve_argument': 'r1', 'data_abort_type': 4,
         'c_stack_alignment': 8, 'restore_original_sp': True, 'fixed_register': 'r9'}
SITE_LENGTHS = {'user_frame_save': None, 'user_undef_call': 4,
                'kernel_undef_call': 4, 'data_abort_call': 8}


def _keys(value, expected, name):
    if not isinstance(value, dict) or set(value) != set(expected):
        raise ValueError(f'Incomplete or unknown SWP {name}')


def _address(value, name):
    if not isinstance(value, str) or not re.fullmatch(r'0x[0-9a-f]{8}', value):
        raise ValueError(f'Malformed SWP address: {name}')
    address = int(value, 16)
    if address % 4 or not 0xc0000000 <= address < 0xe0000000:
        raise ValueError(f'Invalid ARM SWP address: {name}')
    return address


def validate_swp_bindings(profile):
    """Require the reviewed hash, complete frame, call states and site guards.

    These are ABI facts. Actual source bytes still need verify_swp_sites at
    integration time; neither selection nor an emitter installs a hook.
    """
    contract = select_contract(profile.get('kernel_sha256'), profile.get('build'))
    swp = profile.get('swp_binding')
    _keys(swp, ('version', 'policy', 'symbols', 'saved_state', 'entry',
                'allowed_hook', 'sites'), 'binding')
    if type(swp['version']) is not int or swp['version'] != 1 or swp['policy'] != POLICY:
        raise ValueError('Unsupported SWP policy')
    if swp['allowed_hook'] != 'user_undef_call':
        raise ValueError('Only the user undefined call may select the SWP bridge')
    _keys(swp['symbols'], SYMBOLS, 'symbol set')
    for role, record in swp['symbols'].items():
        _keys(record, ('symbol', 'address', 'state'), 'symbol record')
        if record['symbol'] != SYMBOLS[role] or record['state'] != 'arm':
            raise ValueError(f'Wrong SWP symbol or instruction state: {role}')
        _address(record['address'], role)
    if len({record['address'] for record in swp['symbols'].values()}) != len(SYMBOLS):
        raise ValueError('SWP callbacks alias')
    if (swp['symbols']['current_thread']['address'] !=
            profile['storage_symbols']['current_thread']['address']):
        raise ValueError('Inconsistent current-thread binding')
    _keys(swp['saved_state'], FRAME, 'saved-state layout')
    if swp['saved_state'] != FRAME or any(type(value) is not int
                                         for value in swp['saved_state'].values()):
        raise ValueError('Unsupported SWP saved-state layout')
    entry = swp['entry']
    _keys(entry, (*ENTRY, 'current_thread_source'), 'entry ABI')
    source = 'r9' if contract.build == '4A102' else 'tpidrprw'
    if (any(entry[key] != value or type(entry[key]) is not type(value)
            for key, value in ENTRY.items()) or entry['current_thread_source'] != source or
            profile['cpu_lifecycle']['thread_cpu_data']['source'] != source):
        raise ValueError('Unsupported SWP call or current-thread ABI')
    _keys(swp['sites'], SITE_LENGTHS, 'site set')
    intervals = []
    for name, site in swp['sites'].items():
        _keys(site, ('address', 'length', 'expected_bytes_sha256'), 'site guard')
        expected = SITE_LENGTHS[name]
        if expected is None:
            expected = 40 if contract.build == '4A102' else 36
        if (type(site['length']) is not int or site['length'] != expected or
                not isinstance(site['expected_bytes_sha256'], str) or
                not re.fullmatch(r'[0-9a-f]{64}', site['expected_bytes_sha256'])):
            raise ValueError(f'Invalid SWP site length or hash: {name}')
        start = _address(site['address'], name)
        if start + site['length'] > 0xe0000000:
            raise ValueError('SWP site crosses the supported kernel range')
        intervals.append((start, start + site['length']))
    intervals.sort()
    if any(left[1] > right[0] for left, right in zip(intervals, intervals[1:])):
        raise ValueError('SWP site guards overlap')
    sites = swp['sites']
    user = int(sites['user_undef_call']['address'], 16)
    if (int(sites['user_frame_save']['address'], 16) + sites['user_frame_save']['length'] != user or
            int(sites['kernel_undef_call']['address'], 16) != user + 0x40):
        raise ValueError('Inconsistent user/kernel undefined entry geometry')
    return swp


def swp_addresses(profile):
    swp = validate_swp_bindings(profile)
    return {role: int(record['address'], 16) for role, record in swp['symbols'].items()}


def verify_swp_sites(profile, read_virtual):
    """Compare caller-provided original bytes against every reviewed guard.

    The callback takes (virtual_address, length). This does not write memory,
    load firmware files or accept a previously changed user-undef call.
    """
    swp = validate_swp_bindings(profile)
    for name, site in swp['sites'].items():
        data = read_virtual(int(site['address'], 16), site['length'])
        if (not isinstance(data, bytes) or len(data) != site['length'] or
                hashlib.sha256(data).hexdigest() != site['expected_bytes_sha256']):
            raise ValueError(f'SWP original site guard mismatch: {name}')
    return True


def emit_swp_kernel_ops(profile, name):
    """Emit typed callback data; no instructions, platform policy or hook."""
    if not isinstance(name, str) or not re.fullmatch(r'[a-zA-Z_][a-zA-Z0-9_]*', name):
        raise ValueError('Invalid generated C identifier')
    addresses = swp_addresses(profile)
    types = {'current_thread': 'uintptr_t (*)(void)',
             'copyin': 'int (*)(const void *, void *, uint32_t)',
             'stock_undef': 'void (*)(uint32_t *, uintptr_t)',
             'stock_abort': 'void (*)(uint32_t *, uint32_t)'}
    lines = ['/* Original generated SWP ABI metadata; no Apple code. */',
             '#include "swp_bridge.h"', f'const struct ahv_swp_kernel_ops {name} = {{']
    lines += [f'    .{role} = ({types[role]})(uintptr_t)0x{addresses[role]:08x}u,'
              for role in SYMBOLS]
    return '\n'.join([*lines, '};', ''])
