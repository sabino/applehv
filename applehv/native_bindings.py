"""Reviewed native adapter bindings selected only by exact kernel content.

The data table records ABI facts. Selecting it does not validate an untested
adapter, substitute firmware instructions, or establish a successful boot.
"""
import json
from pathlib import Path
import re

from applehv.cpu_bindings import validate_cpu_bindings
from applehv.swp_bindings import validate_swp_bindings

TABLE = Path(__file__).resolve().parents[1] / 'specs/guest/native-bindings.json'
OBJECT_SLOTS = (
    'destruct', 'delete', 'get_meta', 'read32', 'eject', 'format',
    'capacities', 'lock_media', 'sync', 'vendor', 'product', 'revision',
    'info', 'block_size', 'ejectable', 'lockable', 'max_read', 'max_write',
    'max_block', 'media', 'poll', 'removable', 'write_protected')
META_SLOTS = ('destruct', 'delete', 'alloc')
LAYOUT_FIELDS = ('object_bytes', 'object_table_bytes', 'meta_bytes',
                 'meta_table_bytes', 'meta_parent_offset', 'meta_count_offset')
STORAGE_SYMBOLS = frozenset((
    'object_vtable', 'meta_vtable', 'parent_meta', 'pre_load', 'post_load',
    'meta_construct', 'meta_lookup', 'instance_constructed', 'meta_destruct',
    'object_alloc', 'object_delete', 'object_construct', 'object_destruct',
    'object_init', 'object_release', 'parent_service', 'attach',
    'register_service', 'io_map', 'map_device', 'log', 'panic',
    'call_allocate', 'call_enter', 'call_free', 'delay_us',
    'descriptor_length', 'descriptor_direction', 'descriptor_write',
    'descriptor_read', 'queue_lock_alloc', 'queue_lock_free', 'queue_lock',
    'queue_unlock', 'current_thread', 'symbol_create', 'assert_wait_timeout',
    'thread_block', 'load_storage', 'unserialize_xml', 'register_kext',
    'service_matching', 'wait_for_service', 'get_platform', 'get_power_root'))


def storage_addresses(profile):
    """Return validated AArch32 addresses; preserve ARM/Thumb/data distinctions."""
    symbols = profile['storage_symbols']
    if set(symbols) != STORAGE_SYMBOLS:
        raise ValueError('Incomplete or unknown storage symbol binding')
    registration = profile['storage_registration']
    if (type(registration['requires_kext_record']) is not bool or
            registration['module_identifier'] != 'org.applehv.A64MMC'):
        raise ValueError('Invalid original storage module identity')
    addresses = {}
    for name, record in symbols.items():
        value = int(record['address'], 16)
        state = record['state']
        optional = name in ('unserialize_xml', 'register_kext')
        if optional and not registration['requires_kext_record']:
            valid = value == 0 and state == 'absent'
        elif name in ('object_vtable', 'meta_vtable', 'parent_meta'):
            valid = 0xc0000000 <= value < 0xe0000000 and value % 4 == 0 and state == 'data'
        else:
            valid = (0xc0000000 <= value < 0xe0000000 and
                     ((state == 'thumb' and value & 1) or
                      (state == 'arm' and value % 4 == 0)))
        if not valid:
            raise ValueError(f'Invalid storage address or instruction state: {name}')
        addresses[name] = value
    return addresses


def validate_storage_layout(layout):
    if set(layout) != set(LAYOUT_FIELDS) | {'object_slots', 'meta_slots'}:
        raise ValueError('Incomplete or unknown storage layout field')
    limits = {'object_bytes': 0x1000, 'object_table_bytes': 0x400,
              'meta_bytes': 0x18, 'meta_table_bytes': 0x50}
    for key in LAYOUT_FIELDS:
        value = layout[key]
        if type(value) is not int or value <= 0 or value % 4:
            raise ValueError('Storage layout fields must be positive aligned integers')
        if key in limits and value > limits[key]:
            raise ValueError('Storage layout exceeds native buffer bounds')
    parent, count = layout['meta_parent_offset'], layout['meta_count_offset']
    if max(parent, count) >= layout['meta_bytes'] or parent == count:
        raise ValueError('Storage meta fields overlap or exceed the object')
    for key, names, bound in (
        ('object_slots', OBJECT_SLOTS, layout['object_table_bytes']),
        ('meta_slots', META_SLOTS, layout['meta_table_bytes'])):
        slots = layout[key]
        if set(slots) != set(names):
            raise ValueError('Incomplete or unknown storage method slot')
        offsets = [slots[name] for name in names]
        if any(type(value) is not int or value < 0 or value % 4 or value >= bound
               for value in offsets) or len(set(offsets)) != len(offsets):
            raise ValueError('Storage method slots overlap or exceed their table')
    return layout


def select_bindings(kernel_sha256, build=None):
    table = json.loads(TABLE.read_text())
    if table['schema_version'] != 1:
        raise ValueError('Unsupported native binding schema')
    profiles = table['profiles']
    if build is not None and build not in profiles:
        raise ValueError('Unknown native binding build')
    matches = [(name, profile) for name, profile in profiles.items()
               if profile['kernel_sha256'] == kernel_sha256 and
               (build is None or name == build)]
    if len(matches) != 1:
        raise ValueError('Kernel hash does not match a reviewed native binding')
    name, profile = matches[0]
    validate_storage_layout(profile['storage_layout'])
    storage_addresses(profile)
    validate_aes_layout(profile['aes_layout'])
    aes_addresses(profile)
    validate_cpu_bindings(profile)
    validate_swp_bindings(profile)
    return {'build': name, **profile}


def emit_storage_layout(profile, name):
    if not re.fullmatch(r'[a-zA-Z_][a-zA-Z0-9_]*', name):
        raise ValueError('Invalid generated C identifier')
    layout = validate_storage_layout(profile['storage_layout'])
    lines = ['/* Original generated ABI metadata; no Apple code. */',
             '#include "layout.h"', f'const AhvMmcNubLayout {name} = {{']
    lines += [f'    .{key} = {layout[key]:#x}u,' for key in LAYOUT_FIELDS]
    for key, names, prefix in (
        ('object_slots', OBJECT_SLOTS, 'AHV_MMC_SLOT_'),
        ('meta_slots', META_SLOTS, 'AHV_MMC_META_')):
        lines.append(f'    .{key} = {{')
        lines += [f'        [{prefix}{method.upper()}] = {layout[key][method]:#x}u,'
                  for method in names]
        lines.append('    },')
    lines.append('};')
    return '\n'.join(lines) + '\n'


AES_OBJECT_SLOTS = ('destruct', 'delete', 'get_meta', 'start', 'async', 'sync', 'schedule')
AES_COMMAND_FIELDS = ('input', 'output', 'bytes', 'iv', 'decrypt', 'key_spec',
                      'input_offset', 'output_offset', 'quantum_max', 'completed',
                      'quantum', 'status', 'callback', 'refcon')
AES_LAYOUT_FIELDS = (*LAYOUT_FIELDS, 'sync_limit_offset', 'max_bytes_offset',
                     'physical_alignment_offset',
                     'progress_slot', 'perform_slot', 'descriptor_read_slot',
                     'descriptor_write_slot', 'descriptor_release_slot', 'command_bytes')
AES_SYMBOLS = frozenset(('object_vtable', 'meta_vtable', 'parent_meta',
                         'object_construct', 'object_destruct', 'object_init',
                         'parent_service', 'base_start', 'descriptor_allocate',
                         'encrypt_key', 'decrypt_key', 'encrypt_cbc', 'decrypt_cbc'))


def validate_aes_layout(layout):
    if set(layout) != set(AES_LAYOUT_FIELDS) | {'object_slots', 'meta_slots', 'command_fields'}:
        raise ValueError('Incomplete or unknown AES layout field')
    limits = {'object_bytes': 0x1000, 'object_table_bytes': 0x400,
              'meta_bytes': 0x18, 'meta_table_bytes': 0x50, 'command_bytes': 0x100}
    for key in AES_LAYOUT_FIELDS:
        value = layout[key]
        minimum = 0 if key == 'physical_alignment_offset' else 1
        if type(value) is not int or value < minimum or value % 4:
            raise ValueError('AES layout fields must be aligned integers; only optional alignment may be zero')
        if key in limits and value > limits[key]:
            raise ValueError('AES layout exceeds native buffer bounds')
    object_fields = ('sync_limit_offset', 'max_bytes_offset')
    if layout['physical_alignment_offset']:
        object_fields += ('physical_alignment_offset',)
    for fields, bound in (
            (('meta_parent_offset', 'meta_count_offset'), layout['meta_bytes']),
            (object_fields, layout['object_bytes']),
            (('progress_slot', 'perform_slot'), layout['object_table_bytes']),
            (('descriptor_read_slot', 'descriptor_write_slot', 'descriptor_release_slot'), 0x400)):
        values = [layout[field] for field in fields]
        if max(values) >= bound or len(set(values)) != len(values):
            raise ValueError('AES fields overlap or exceed their object')
    for key, names, bound in (
            ('object_slots', AES_OBJECT_SLOTS, layout['object_table_bytes']),
            ('meta_slots', META_SLOTS, layout['meta_table_bytes']),
            ('command_fields', AES_COMMAND_FIELDS, layout['command_bytes'])):
        values = layout[key]
        if set(values) != set(names):
            raise ValueError('Incomplete or unknown AES slot or command field')
        offsets = list(values.values())
        if (any(type(value) is not int or value < 0 or value % 4 or value >= bound
                for value in offsets) or len(set(offsets)) != len(offsets) or
                (key == 'command_fields' and 0 in offsets)):
            raise ValueError('AES offsets overlap or exceed their bounds')
    if {layout['progress_slot'], layout['perform_slot']} & set(layout['object_slots'].values()):
        raise ValueError('AES override overlaps an inherited operation')
    return layout


def aes_addresses(profile):
    overrides = profile['aes_symbols']
    if set(overrides) != AES_SYMBOLS:
        raise ValueError('Incomplete or unknown AES symbol binding')
    registration = profile['aes_registration']
    if (type(registration['requires_kext_record']) is not bool or
            registration['requires_kext_record'] !=
            profile['storage_registration']['requires_kext_record'] or
            registration['module_identifier'] != 'org.applehv.SoftwareAES'):
        raise ValueError('Invalid original AES module identity')
    addresses = storage_addresses(profile)
    for name, record in overrides.items():
        value, state = int(record['address'], 16), record['state']
        if name in ('object_vtable', 'meta_vtable', 'parent_meta'):
            valid = state == 'data' and value % 4 == 0
        else:
            valid = ((state == 'thumb' and value & 1) or
                     (state == 'arm' and value % 4 == 0))
        if not (valid and 0xc0000000 <= value < 0xe0000000):
            raise ValueError(f'Invalid AES address or instruction state: {name}')
        addresses[name] = value
    return addresses


def emit_aes_layout(profile, name):
    if not re.fullmatch(r'[a-zA-Z_][a-zA-Z0-9_]*', name):
        raise ValueError('Invalid generated C identifier')
    layout = validate_aes_layout(profile['aes_layout'])
    lines = ['/* Original generated ABI metadata; no Apple code. */',
             '#include "layout.h"', f'const AhvAesServiceLayout {name} = {{']
    lines += [f'    .{key} = {layout[key]:#x}u,' for key in AES_LAYOUT_FIELDS]
    for key, names, prefix in (
            ('object_slots', AES_OBJECT_SLOTS, 'AHV_AES_SLOT_'),
            ('meta_slots', META_SLOTS, 'AHV_AES_META_'),
            ('command_fields', AES_COMMAND_FIELDS, 'AHV_AES_COMMAND_')):
        lines.append(f'    .{key} = {{')
        lines += [f'        [{prefix}{field.upper()}] = {layout[key][field]:#x}u,'
                  for field in names]
        lines.append('    },')
    lines.append('};')
    return '\n'.join(lines) + '\n'
