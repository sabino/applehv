"""Exact-build native-driver reservations below XNU's first free page.

This describes original adapter RAM, not physical media. It never changes
the 4A102 layout or accesses a device.
"""
import hashlib
import json
import re
from pathlib import Path
import struct

from .kernel_entry import CONTRACTS
from .memory_layout import MemoryRange, validate_memory_layout

TABLE = Path(__file__).resolve().parents[1] / 'specs/guest/native-driver-regions.json'


def select_regions(kernel_sha256, build, table=None):
    if build != '7E18' or kernel_sha256 != CONTRACTS['7E18'].kernel_sha256:
        raise ValueError('Native driver region requires the exact 7E18 kernel')
    plan = json.loads((Path(table) if table is not None else TABLE).read_text())
    return validate_regions(plan, kernel_sha256, build)


def validate_regions(plan, kernel_sha256, build):
    if build != '7E18' or kernel_sha256 != CONTRACTS['7E18'].kernel_sha256:
        raise ValueError('Native driver region requires the exact 7E18 kernel')
    if (not isinstance(plan, dict) or set(plan) != {'version', 'build', 'kernel_sha256', 'physical_base',
                     'virtual_base', 'arena_bytes', 'old_first_free',
                     'first_free', 'slots', 'cpu_table_guard'} or
            type(plan['version']) is not int or plan['version'] != 1 or
            plan['build'] != build or plan['kernel_sha256'] != kernel_sha256 or
            (plan['physical_base'], plan['virtual_base'], plan['arena_bytes'],
             plan['old_first_free']) != (0x50000000, 0xc0000000, 0x07400000,
                                        0x50840000)):
        raise ValueError('Native driver region identity differs')
    first = plan['first_free']
    if (type(first) is not int or first % 0x4000 or
            not plan['old_first_free'] < first <= 0x51000000 or
            not isinstance(plan['slots'], dict) or
            set(plan['slots']) != {'input', 'camera', 'usb', 'sensors', 'spare'}):
        raise ValueError('Invalid native driver frontier or slots')
    guard = plan['cpu_table_guard']
    if (not isinstance(guard, dict) or set(guard) != {
            'policy_bytes', 'policy_sha256', 'offset', 'prefix_sha256'} or
            type(guard['policy_bytes']) is not int or
            guard['policy_bytes'] != 65536 or
            type(guard['offset']) is not int or guard['offset'] != 0x4658 or
            any(not isinstance(guard[name], str) or not re.fullmatch(
                '[0-9a-f]{64}', guard[name])
                for name in ('policy_sha256', 'prefix_sha256'))):
        raise ValueError('Invalid native CPU table guard')
    spans = []
    for name, slot in plan['slots'].items():
        if not isinstance(slot, dict) or set(slot) != {'physical', 'bytes'}:
            raise ValueError('Invalid native driver slot: ' + name)
        spans.append(MemoryRange(name, slot['physical'], slot['bytes']))
    validate_memory_layout(
        (MemoryRange('native-driver-extension', plan['old_first_free'],
                     first - plan['old_first_free']),), spans)
    ordered = sorted(spans, key=lambda item: item.start)
    if (ordered[0].start != plan['old_first_free'] or ordered[-1].end != first or
            any(a.end != b.start for a, b in zip(ordered, ordered[1:])) or
            any(plan['slots'][name]['bytes'] < minimum for name, minimum in
                (('input', 65536), ('camera', 65536), ('usb', 131072),
                 ('sensors', 65536)))):
        raise ValueError('Native slots leave a gap or lack required headroom')
    return plan


def virtual_slot(plan, name):
    slot = plan['slots'][name]
    start = slot['physical'] - plan['physical_base'] + plan['virtual_base']
    return start, start + slot['bytes']


def relocate_cpu_table_guard(policy, plan):
    """Move the original CPU adapter's entry-table comparison with bootargs.

    This is a checked literal in our own glue, not a guest instruction or a
    scan for matching words. Other equal-valued literals stay untouched.
    Keeping the old comparison makes cold entry stop before XNU's UART.
    """
    validate_regions(plan, CONTRACTS['7E18'].kernel_sha256, '7E18')
    guard = plan['cpu_table_guard']
    offset = guard['offset']
    if (len(policy) != guard['policy_bytes'] or
            hashlib.sha256(policy).hexdigest() != guard['policy_sha256'] or
            hashlib.sha256(policy[offset:offset + 16]).hexdigest() !=
            guard['prefix_sha256'] or
            struct.unpack_from('<I', policy, offset)[0] != plan['old_first_free']):
        raise ValueError('Original native CPU table binding differs')
    result = bytearray(policy)
    struct.pack_into('<I', result, offset, plan['first_free'])
    return bytes(result)


def reserve_bootargs(bootargs, plan, loads):
    """Move only the frontier after checking every fixed load against it.

    Every slot is reserved even when its payload is not loaded yet. ``loads``
    lists the existing page-rounded loads below the old frontier. Payloads in
    the new slots are checked by their builders and the complete boot-layout
    validator. Their contents/hashes are a separate caller responsibility.
    """
    validate_regions(plan, CONTRACTS['7E18'].kernel_sha256, '7E18')
    if len(bootargs) != 4096:
        raise ValueError('Expected a complete boot-argument page')
    words = struct.unpack_from('<5I', bootargs)
    if words != (0x00060001, plan['virtual_base'], plan['physical_base'],
                 plan['arena_bytes'], plan['old_first_free']):
        raise ValueError('7E18 boot arguments or allocator frontier differs')
    slots = tuple(MemoryRange('native-' + name, slot['physical'], slot['bytes'])
                  for name, slot in plan['slots'].items())
    allocator = MemoryRange('xnu-allocator', plan['first_free'],
                            plan['physical_base'] + plan['arena_bytes'] -
                            plan['first_free'])
    validate_memory_layout(
        (MemoryRange('advertised-xnu-ram', plan['physical_base'],
                     plan['arena_bytes']),), (*tuple(loads), *slots, allocator))
    result = bytearray(bootargs)
    struct.pack_into('<I', result, 16, plan['first_free'])
    return bytes(result)
