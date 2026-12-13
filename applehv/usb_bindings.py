"""Exact 7E18 peripheral ABI; original metadata, no firmware bytes.

The current native gate constructs and disposes an unpublished controller.
Enumeration/publication cannot be enabled by changing a readiness boolean.
"""
import hashlib
import json
from pathlib import Path
import zlib

from applehv.input_bindings import _symbol
from applehv.kernel_entry import select_contract

TABLE = Path(__file__).resolve().parents[1] / 'specs/guest/usb-bindings.json'
SYMBOLS = frozenset(('controller_vtable', 'controller_meta', 'controller_meta_vtable',
                    'metaclass_constructor', 'constructor',
                    'allocate_object', 'instance_constructed', 'instance_count',
                    'deleting_destructor', 'service_init', 'service_start',
                    'service_stop', 'service_attach', 'service_detach',
                    'create_loop', 'create_gate', 'add_event', 'remove_event',
                    'dynamic_cast', 'load_kext', 'platform',
                    'family_start', 'family_initialize', 'family_complete',
                    'family_control_receive', 'family_connect', 'family_disconnect',
                    'gate_run_action', 'event_loop', 'registry_set_property',
                    'dictionary_create', 'array_create', 'string_create',
                    'number_create', 'boolean_get', 'dictionary_insert',
                    'array_append', 'array_count', 'array_get', 'data_length',
                    'data_bytes', 'configuration_descriptor', 'configuration_interfaces',
                    'interface_alternates', 'interface_pipe_count', 'interface_pipe',
                    'interface_class', 'interface_subclass', 'interface_protocol',
                    'pipe_direction', 'pipe_type', 'pipe_mps', 'pipe_interval',
                    'at_interrupt_context'))
LAYOUT = dict(object_bytes=0x110, vtable_bytes=0x39c, meta_count_offset=0x14,
              release_slot=0x14, deleting_destructor_slot=4,
              get_meta_slot=0x1c, init_slot=0x64, start_slot=0x174,
              stop_slot=0x178, attach_slot=0x1d0, detach_slot=0x1d4,
              get_loop_slot=0x1dc, gate_offset=0x50,
              hardware_first_slot=0x34c, hardware_last_slot=0x38c,
              reset_slot=0x394, request_bytes=0x30,
              request_length_offset=0x1c, request_actual_offset=0x20,
              request_sync_offset=0x19, endpoint_numbers=6, fifo_bytes=8192)
METHODS = dict(deleting_destructor='deleting_destructor_slot',
               service_init='init_slot', service_attach='attach_slot',
               service_detach='detach_slot', family_start='start_slot')


def validate_usb_bindings(p):
    if not isinstance(p, dict) or set(p) != {
            'build', 'kernel_sha256', 'policy', 'native_publication_ready',
            'symbols', 'layout', 'vtable_sha256', 'missing_boundaries'}:
        raise ValueError('Incomplete USB ABI profile')
    c = select_contract(p['kernel_sha256'], p['build'])
    if c.build != '7E18' or p['policy'] != 'original-musb-stock-peripheral-family':
        raise ValueError('USB ABI requires reviewed 7E18 identity')
    if p['native_publication_ready'] is not False:
        raise ValueError('Unvalidated USB publication cannot be enabled')
    if not isinstance(p['symbols'], dict) or set(p['symbols']) != SYMBOLS:
        raise ValueError('Incomplete USB ABI symbols')
    for name, record in p['symbols'].items():
        _symbol(record, name + '_vtable' if name.endswith('_meta') else name)
    if p['layout'] != LAYOUT or any(type(p['layout'].get(k)) is not int for k in LAYOUT):
        raise ValueError('USB layout differs from reviewed ABI')
    if (not isinstance(p['vtable_sha256'], str) or len(p['vtable_sha256']) != 64 or
            any(x not in '0123456789abcdef' for x in p['vtable_sha256'])):
        raise ValueError('Invalid full USB vtable guard')
    if (not isinstance(p['missing_boundaries'], list) or not p['missing_boundaries'] or
            any(not isinstance(x, str) or not x.strip() for x in p['missing_boundaries'])):
        raise ValueError('USB readiness requires explicit remaining gates')
    return p


def select_usb_bindings(kernel_sha256, build=None, table_path=TABLE):
    c = select_contract(kernel_sha256, build)
    table = json.loads(Path(table_path).read_text())
    if (set(table) != {'version', 'profiles'} or type(table['version']) is not int or
            table['version'] != 1 or not isinstance(table['profiles'], dict) or
            set(table['profiles']) != {'7E18'} or c.build != '7E18'):
        raise ValueError('No reviewed USB ABI for this build')
    p = validate_usb_bindings(table['profiles'][c.build])
    if p['build'] != c.build or p['kernel_sha256'] != kernel_sha256:
        raise ValueError('USB table identity differs')
    return p


def verify_usb_prefixes(profile, read_virtual):
    p = validate_usb_bindings(profile)
    for name, record in p['symbols'].items():
        raw = read_virtual(int(record['address'], 16) & ~1, 16)
        if len(raw) != 16 or hashlib.sha256(raw).hexdigest() != record['prefix_sha256']:
            raise ValueError('USB prefix differs: ' + name)
    vt = int(p['symbols']['controller_vtable']['address'], 16)
    table = read_virtual(vt, p['layout']['vtable_bytes'])
    if (len(table) != p['layout']['vtable_bytes'] or
            hashlib.sha256(table).hexdigest() != p['vtable_sha256']):
        raise ValueError('Full USB vtable differs')
    for name, key in METHODS.items():
        expected = int(p['symbols'][name]['address'], 16).to_bytes(4, 'little')
        if read_virtual(vt + p['layout'][key], 4) != expected:
            raise ValueError('USB method pointer differs: ' + name)


def emit_usb_header(profile, read_virtual):
    p = validate_usb_bindings(profile)
    verify_usb_prefixes(p, read_virtual)
    lines = ['/* Private numeric ABI, checked against immutable 7E18 kernel. */',
             '#define AHV_USB_NATIVE_PUBLICATION_READY 0']
    for name, r in sorted(p['symbols'].items()):
        lines.append(f'#define AHV_USB_{name.upper()} {int(r["address"], 16):#x}u')
    for name, value in sorted(p['layout'].items()):
        lines.append(f'#define AHV_USB_{name.upper()} {value:#x}u')
    vt = int(p['symbols']['controller_vtable']['address'], 16)
    raw = read_virtual(vt, p['layout']['vtable_bytes'])
    lines.append(f'#define AHV_USB_VTABLE_CRC32 {zlib.crc32(raw):#x}u')
    lines.append('static const struct { uint32_t address, bytes, crc32; } usb_guards[] = {')
    for name, r in sorted(p['symbols'].items()):
        # gMetaClass is zero in the immutable image. Its normal constructor
        # installs the live vptr and mutable name/count fields. Check that
        # live vptr after loadKext; CRC only immutable code and vtables here.
        if name == 'controller_meta':
            continue
        address = int(r['address'], 16) & ~1
        count = 16
        lines.append(f'    {{{address:#x}u, {count}u, '
                     f'{zlib.crc32(read_virtual(address, count)):#x}u}},')
    lines.append('};')
    return '\n'.join(lines) + '\n'
