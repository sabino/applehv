"""Exact 7E18 sensor ABI facts, independently gated from native publication.

Only original metadata is tracked. The MPU/STK/GPIO protocol code has no Apple
addresses; a future module must verify this table before installing callbacks.
The current table deliberately does not authorize a runtime sensor provider.
"""
import hashlib
import json
import zlib
from pathlib import Path

from applehv.input_bindings import _symbol
from applehv.kernel_entry import select_contract

TABLE = Path(__file__).resolve().parents[1] / 'specs/guest/sensor-bindings.json'
SYMBOLS = frozenset(('accelerometer_factory', 'accelerometer_vtable',
                    'hardware_init', 'sensor_enable', 'sample',
                    'dispatch_accelerometer', 'dispatch_ambient', 'uptime',
                    'hardware_start', 'hardware_stop', 'free', 'probe',
                    'set_properties', 'open', 'close', 'set_power_state',
                    'supports_shake', 'shake_enable', 'shake_threshold',
                    'enabled', 'get_workloop', 'system_shutdown', 'read_interrupt',
                    'service_init', 'service_start', 'base_hid_free',
                    'base_hid_open', 'base_hid_close', 'base_hid_is_open',
                    'base_hid_properties', 'create_loop', 'create_gate',
                    'create_timer', 'add_event', 'remove_event', 'run_gate',
                    'arm_timer', 'cancel_timer', 'dynamic_cast',
                    'dictionary_meta', 'number_meta', 'load_kext',
                    'platform', 'set_property_string', 'set_property_number',
                    'parent_vtable', 'allocate_class', 'parent_init',
                    'parent_start', 'parent_get_workloop',
                    'dictionary_meta_vtable', 'number_meta_vtable'))
# Exact 7E18 core-class identities. These objects reside in zero-fill memory;
# constructors set their vptrs. They must never be compared with a file CRC.
METACLASS_OBJECTS = dict(dictionary_meta=0xc023881c, number_meta=0xc0238864)
# The raw diagnostic calls no Apple ABI and must not depend on kext loading.
# These immutable main-kernel code anchors supplement full-hash selection.
DIAGNOSTIC_ANCHORS = frozenset(('uptime', 'dynamic_cast'))
LAYOUT = dict(object_bytes=0xb0, hardware_start_slot=0x34c,
              hardware_init_slot=0x3e0, sensor_enable_slot=0x3e4,
              sample_slot=0x3e8, dispatch_accelerometer_slot=0x3bc,
              primary_usage_page=0xff00, primary_usage=3, event_type=13,
              coordinate_fraction_bits=16, report_interval_min_us=10000,
              stock_orientation_flags=1,
              vtable_bytes=0x3f0, free_slot=0x48, service_init_slot=0x64,
              set_properties_slot=0xc0, system_shutdown_slot=0x160,
              probe_slot=0x170, service_start_slot=0x174,
              open_slot=0x188, close_slot=0x18c, set_power_state_slot=0x30c,
              hardware_stop_slot=0x350, get_workloop_slot=0x3cc,
              shake_enable_slot=0x3d0, shake_threshold_slot=0x3d4,
              enabled_slot=0x3d8, supports_shake_slot=0x3dc,
              object_gate_offset=0x84, object_timer_offset=0x88,
              object_loop_offset=0x8c, object_interval_offset=0x94,
              object_orientation_offset=0x98, object_enabled_offset=0xac,
              retain_slot=0x10, release_slot=0x14,
              attach_slot=0x1d0, detach_slot=0x1d4,
              dictionary_get_slot=0xac, number_value_slot=0x64,
              set_property_number_slot=0x80, read_interrupt_slot=0x3ec,
              parent_vtable_bytes=0x34c, parent_get_workloop_slot=0x1dc)
METHODS = dict(hardware_init='hardware_init_slot',
               sensor_enable='sensor_enable_slot', sample='sample_slot',
               dispatch_accelerometer='dispatch_accelerometer_slot',
               hardware_start='hardware_start_slot', hardware_stop='hardware_stop_slot',
               free='free_slot', probe='probe_slot', service_init='service_init_slot',
               service_start='service_start_slot', set_properties='set_properties_slot',
               open='open_slot', close='close_slot', set_power_state='set_power_state_slot',
               get_workloop='get_workloop_slot', shake_enable='shake_enable_slot',
               shake_threshold='shake_threshold_slot', enabled='enabled_slot',
               supports_shake='supports_shake_slot', system_shutdown='system_shutdown_slot',
               set_property_number='set_property_number_slot',
               read_interrupt='read_interrupt_slot')


def validate_sensor_bindings(profile):
    if not isinstance(profile, dict) or set(profile) != {
            'build', 'kernel_sha256', 'policy', 'native_provider_ready',
            'symbols', 'layout', 'missing_boundaries'}:
        raise ValueError('Incomplete sensor binding profile')
    contract = select_contract(profile['kernel_sha256'], profile['build'])
    if contract.build != '7E18':
        raise ValueError('Sensor ABI is reviewed only for 7E18')
    if profile['policy'] != 'original-protocol-stock-hid-research':
        raise ValueError('Unknown sensor binding policy')
    if profile['native_provider_ready'] is not False:
        raise ValueError('Unvalidated sensor provider cannot be enabled')
    if (not isinstance(profile['symbols'], dict) or
            set(profile['symbols']) != SYMBOLS):
        raise ValueError('Incomplete sensor ABI symbols')
    for name, record in profile['symbols'].items():
        # The shared input validator recognizes data records by its vtable
        # suffix. Apply that same aligned-data check to metaclass pointers.
        _symbol(record, name + '_vtable' if name.endswith('_meta') else name)
    if (profile['layout'] != LAYOUT or any(
            type(profile['layout'].get(key)) is not int for key in LAYOUT)):
        raise ValueError('Sensor event/layout facts differ')
    if (not isinstance(profile['missing_boundaries'], list) or
            not profile['missing_boundaries'] or any(
                not isinstance(item, str) or not item.strip()
                for item in profile['missing_boundaries'])):
        raise ValueError('Sensor publication gate requires explicit boundaries')
    return profile


def select_sensor_bindings(kernel_sha256, build=None, table_path=TABLE):
    contract = select_contract(kernel_sha256, build)
    table = json.loads(Path(table_path).read_text())
    if set(table) != {'version', 'profiles'} or type(table['version']) is not int or table['version'] != 1:
        raise ValueError('Unknown sensor binding table')
    if not isinstance(table['profiles'], dict) or set(table['profiles']) != {'7E18'}:
        raise ValueError('Sensor table must contain exactly the reviewed profile')
    if contract.build not in table['profiles']:
        raise ValueError('No reviewed sensor binding for this build')
    selected = validate_sensor_bindings(table['profiles'][contract.build])
    if selected['build'] != contract.build or selected['kernel_sha256'] != kernel_sha256:
        raise ValueError('Selected sensor binding identity differs')
    return selected


def verify_sensor_prefixes(profile, read_virtual):
    profile = validate_sensor_bindings(profile)
    for name, record in profile['symbols'].items():
        raw = read_virtual(int(record['address'], 16) & ~1, 16)
        if len(raw) != 16 or hashlib.sha256(raw).hexdigest() != record['prefix_sha256']:
            raise ValueError(f'Sensor ABI prefix differs: {name}')
    for name, expected in METACLASS_OBJECTS.items():
        address = int(profile['symbols'][name]['address'], 16)
        if read_virtual(address, 4) != expected.to_bytes(4, 'little'):
            raise ValueError(f'Sensor metaclass pointer differs: {name}')
    table = int(profile['symbols']['accelerometer_vtable']['address'], 16)
    for name, layout_key in METHODS.items():
        raw = read_virtual(table + profile['layout'][layout_key], 4)
        expected = int(profile['symbols'][name]['address'], 16).to_bytes(4, 'little')
        if raw != expected:
            raise ValueError(f'Sensor ABI method pointer differs: {name}')
    parent = int(profile['symbols']['parent_vtable']['address'], 16)
    for name, slot in (('parent_init', 'service_init_slot'),
                       ('parent_start', 'service_start_slot'),
                       ('parent_get_workloop', 'parent_get_workloop_slot')):
        raw = read_virtual(parent + profile['layout'][slot], 4)
        expected = int(profile['symbols'][name]['address'], 16).to_bytes(4, 'little')
        if raw != expected:
            raise ValueError(f'Sensor parent method pointer differs: {name}')


def require_sensor_provider(profile):
    """Fail explicitly until native lifecycle and physical mapping are proven."""
    profile = validate_sensor_bindings(profile)
    raise NotImplementedError('Native sensor publication pending: ' +
                              '; '.join(profile['missing_boundaries']))


def emit_sensor_header(profile, read_virtual):
    """Private numeric ABI header; never embeds firmware instructions/data.

    Prefixes are checked with SHA-256 against the immutable original. Runtime
    CRC guards cover immutable code/table prefixes and complete copied instance
    tables. Mutable metaclass objects/pointers are checked by live identity,
    never CRC. Raw diagnostic guards cover main-kernel code only and do not
    require any kext or metaclass constructor. Publication remains disabled.
    """
    profile = validate_sensor_bindings(profile)
    verify_sensor_prefixes(profile, read_virtual)
    lines = ['/* Private generated numeric ABI; exact original kernel checked. */',
             '#define AHV_SENSOR_NATIVE_PROVIDER_READY 0']
    for name, record in sorted(profile['symbols'].items()):
        lines.append(f'#define AHV_SENSOR_{name.upper()} {int(record["address"], 16):#x}u')
    for name, address in sorted(METACLASS_OBJECTS.items()):
        lines.append(f'#define AHV_SENSOR_{name.upper()}_OBJECT {address:#x}u')
    for name, value in sorted(profile['layout'].items()):
        lines.append(f'#define AHV_SENSOR_{name.upper()} {value:#x}u')
    for symbol, layout, macro in (
            ('accelerometer_vtable', 'vtable_bytes', 'VTABLE_CRC32'),
            ('parent_vtable', 'parent_vtable_bytes', 'PARENT_VTABLE_CRC32')):
        table = int(profile['symbols'][symbol]['address'], 16)
        size = profile['layout'][layout]
        raw = read_virtual(table, size)
        if len(raw) != size:
            raise ValueError(f'Incomplete {symbol}')
        lines.append(f'#define AHV_SENSOR_{macro} {zlib.crc32(raw):#x}u')
    lines += ['static const struct { uint32_t address, bytes, crc32; } sensor_guards[] = {']
    for name, record in sorted(profile['symbols'].items()):
        if name in METACLASS_OBJECTS:
            continue
        address = int(record['address'], 16) & ~1
        crc = zlib.crc32(read_virtual(address, 16))
        lines.append(f'    {{{address:#x}u, 16u, {crc:#x}u}},')
    lines += ['};', 'static const struct { uint32_t address, bytes, crc32; } sensor_diagnostic_guards[] = {']
    for name in sorted(DIAGNOSTIC_ANCHORS):
        address = int(profile['symbols'][name]['address'], 16) & ~1
        crc = zlib.crc32(read_virtual(address, 16))
        lines.append(f'    {{{address:#x}u, 16u, {crc:#x}u}},')
    lines.append('};')
    return '\n'.join(lines) + '\n'
