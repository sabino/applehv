"""Exact-profile admission for the owner-approved early trial watchdog."""
import hashlib
import json
from pathlib import Path
import struct

TABLE = Path(__file__).resolve().parents[1] / 'specs/guest/trial-watchdog-bindings.json'
INITIALIZER_BASE = 0x40080000


def sha(data):
    return hashlib.sha256(data).hexdigest()


def a64_branch(site, target):
    delta = target - site
    if site & 3 or target & 3 or not -(1 << 27) <= delta < (1 << 27):
        raise ValueError('Trial initializer branch outside A64 range')
    return struct.pack('<I', 0x14000000 | ((delta // 4) & 0x3ffffff))


def thumb_branch_target(site, instruction):
    first, second = struct.unpack('<HH', instruction)
    if first & 0xf800 != 0xf000 or second & 0xd000 != 0x9000:
        raise ValueError('Original nonsecure timer branch is not Thumb B.W')
    sign = (first >> 10) & 1
    i1 = ~(((second >> 13) & 1) ^ sign) & 1
    i2 = ~(((second >> 11) & 1) ^ sign) & 1
    delta = (sign << 24) | (i1 << 23) | (i2 << 22) | ((first & 1023) << 12) | ((second & 2047) << 1)
    if sign:
        delta -= 1 << 25
    return site + 4 + delta


def verify_initializer(data, *, table=None):
    spec = (table or json.loads(TABLE.read_text()))['initializer']
    if (spec['base'] != INITIALIZER_BASE or spec['entry_branch_offset'] != 4 or
            spec['original_resume'] != 0x40080040 or
            spec['slot'] != [0x3c6ec, 0x3c9e0] or
            not any(x['bytes'] == len(data) and x['sha256'] == sha(data)
                    for x in spec['accepted_images'])):
        raise ValueError('Trial initializer differs from accepted original image')
    if data[4:8] != a64_branch(INITIALIZER_BASE + 4, spec['original_resume']):
        raise ValueError('Trial initializer entry contract changed')
    begin, end = spec['slot']
    if any(data[begin:end]):
        raise ValueError('Trial initializer slot is occupied')
    return spec


def verify_trial_watchdog(profile, initializer, kernel, module, *, trial,
                          table=None):
    spec = table or json.loads(TABLE.read_text())
    if (trial is not True or spec.get('version') != 1 or
            profile not in ('m68ap', 'n45ap', 'iphone313')):
        raise ValueError('Watchdog requires an explicit isolated trial profile')
    if spec['watchdog'] != dict(physical_page=0x01c20c00, timeout_seconds=16,
                                mode_owned_mask=0xf1, mode_value=0xb1,
                                config_owned_mask=3, config_value=1,
                                reload_key=0x14af):
        raise ValueError('Trial watchdog register contract changed')
    verify_initializer(initializer, table=spec)
    selected = spec['profiles'][profile]
    base = selected['module_base']
    if (len(module) != 65536 or
            len(kernel) != (8196096 if profile == 'iphone313' else 6726500) or
            selected['build'] != ('7E18' if profile == 'iphone313' else '4A102')):
        raise ValueError('Trial kernel/module size or build changed')
    guard = selected['module_guard_bytes']
    if sha(module[:guard]) != selected['module_guard_sha256']:
        raise ValueError('Trial timer adapter hash changed')
    for name, record in selected['kernel_symbols'].items():
        offset = (record['address'] & ~1) - 0xc0000000
        if offset < 0 or sha(kernel[offset:offset + 32]) != record['prefix32_sha256']:
            raise ValueError('Trial kernel callable changed: ' + name)
    offset = (selected['ns_timer_init'] & ~1) - base
    if sha(module[offset:offset + 32]) != selected['ns_timer_prefix32_sha256']:
        raise ValueError('Trial original timer helper changed')
    if profile != 'iphone313':
        branch = selected['ns_timer_branch_offset']
        if (branch != 4 or thumb_branch_target(base + branch, module[branch:branch + 4])
                != (selected['ns_timer_init'] & ~1)):
            raise ValueError('Trial helper differs from original nonsecure timer branch')
    for key in ('init', 'signal'):
        offset = selected['timer_init_offset' if key == 'init' else 'irq_signal_offset']
        if sha(module[offset:offset + 4]) != selected[key + '_before_sha256']:
            raise ValueError('Trial timer branch changed: ' + key)
    begin, end = selected['slot']
    if profile != 'iphone313' and any(module[begin:end]):
        raise ValueError('Trial legacy watchdog slot is occupied')
    return selected
