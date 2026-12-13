"""Reviewed IOMobileFramebuffer ABI data for the shared display service."""
import json
import re


LAYOUT_FIELDS = (
    'power_requested', 'power_visible', 'power_active', 'power_scanout',
    'default_surface', 'current_swap', 'swap_queue', 'previous_surface',
    'background_color', 'frame_listeners', 'frame_times',
    'surface_allocated', 'surface_width', 'surface_height', 'surface_stride',
    'surface_format', 'surface_length', 'surface_descriptor', 'setup_source_rect')
SYMBOLS = (
    'io_map', 'map_device', 'log', 'panic', 'timer_create', 'timer_cancel',
    'timer_arm', 'dictionary_create', 'physical_descriptor', 'descriptor_length',
    'descriptor_map', 'mapping_address', 'complete_swap', 'frame_tick',
    'frame_notify', 'console', 'meta_cast', 'dictionary_get', 'dictionary_put',
    'number_create', 'property_object', 'property_boolean', 'register_service',
    'dictionary_meta', 'number_meta', 'number_u32', 'number_set',
    'legacy_set_properties', 'global_true_slot', 'display_vtable')
DATA_SYMBOLS = frozenset(('dictionary_meta', 'number_meta', 'global_true_slot',
                          'display_vtable'))
SLOTS = ('work_loop', 'add_event', 'remove_event', 'enable_event', 'release',
         'dictionary_set', 'create_surface', 'surface_descriptor')
METHOD_EXPORTS = {
    'start': 'native_display_start', 'stop': 'native_display_stop',
    'setup': 'native_display_setup', 'kick': 'native_display_kick',
    'validate': 'native_display_validate',
    'validate_memory': 'native_display_validate',
    'power': 'native_display_power', 'default': 'native_display_default',
    'register_write': 'native_display_register_write',
    'register_read': 'native_display_register_read',
    'set_properties': 'native_display_set_properties',
    'gamma': 'native_display_gamma',
}
REQUIRED_METHODS = frozenset(METHOD_EXPORTS) - {'validate_memory', 'gamma'}


def _address(record, data=False):
    if not isinstance(record, dict) or not {'address', 'state'} <= set(record):
        raise ValueError('Incomplete display address record')
    try:
        value = int(record['address'], 16)
    except (TypeError, ValueError) as error:
        raise ValueError('Invalid display address') from error
    state = record['state']
    valid = ((state == 'data' and value % 4 == 0) if data else
             (state == 'arm' and value % 4 == 0 or
              state == 'thumb' and value & 1))
    if not valid or not 0xc0000000 <= value < 0xe0000000:
        raise ValueError('Invalid display address or instruction state')
    return value


def validate_display_bindings(profile):
    binding = profile['display']
    if (set(binding) != {'version', 'layout', 'symbols', 'slots', 'methods',
                         'renderer_environment'} or binding['version'] != 1):
        raise ValueError('Unsupported display binding schema')
    layout = binding['layout']
    if set(layout) != set(LAYOUT_FIELDS) | {'global_surface_property'}:
        raise ValueError('Incomplete display object layout')
    for name in LAYOUT_FIELDS:
        value = layout[name]
        if (type(value) is not int or not 0 <= value < 0x1000 or
                (value == 0 and name != 'setup_source_rect') or
                (name != 'surface_allocated' and value % 4)):
            raise ValueError('Invalid display object offset')
    service_fields = {name: 4 for name in LAYOUT_FIELDS[:11]}
    service_fields.update(swap_queue=8, frame_listeners=8, frame_times=24)
    if layout['setup_source_rect']:
        service_fields['setup_source_rect'] = 16
    surface_fields = {name: 4 for name in LAYOUT_FIELDS[11:18]}
    surface_fields['surface_allocated'] = 1
    for fields in (service_fields, surface_fields):
        spans = sorted((layout[name], layout[name] + size)
                       for name, size in fields.items())
        if (any(end > 0x1000 for _, end in spans) or
                any(end > next_start for (_, end), (next_start, _) in
                    zip(spans, spans[1:]))):
            raise ValueError('Display object fields overlap or exceed bounds')
    if layout['global_surface_property'] not in ('IOCSBufferGlobal', 'IOSurfaceIsGlobal'):
        raise ValueError('Unknown global surface property')
    if set(binding['symbols']) != set(SYMBOLS):
        raise ValueError('Incomplete display symbol bindings')
    for name, record in binding['symbols'].items():
        _address(record, name in DATA_SYMBOLS)
    if set(binding['slots']) != set(SLOTS):
        raise ValueError('Incomplete display callback slots')
    for value in binding['slots'].values():
        if type(value) is not int or value < 0 or value >= 0x800 or value % 4:
            raise ValueError('Invalid display callback slot')
    methods = binding['methods']
    if not REQUIRED_METHODS <= set(methods) <= set(METHOD_EXPORTS):
        raise ValueError('Incomplete display method bindings')
    offsets = []
    for record in methods.values():
        if set(record) != {'slot', 'original'}:
            raise ValueError('Invalid display method record')
        slot = record['slot']
        if type(slot) is not int or not 0 <= slot < 0x800 or slot % 4:
            raise ValueError('Invalid display method slot')
        offsets.append(slot)
        _address(record['original'])
    if len(set(offsets)) != len(offsets):
        raise ValueError('Display methods overlap')
    environment = binding['renderer_environment']
    names = {'CA_ENABLE_MBX2D', 'CA_ENABLE_OGL', 'CA_AUTO_ENABLE_OGL'}
    if environment and (set(environment) != names or set(environment.values()) != {'0'}):
        raise ValueError('Unknown display renderer selection')
    return binding


def verify_display_method_slots(profile, read_u32):
    """Check every selected method against immutable kernel data before use.

    The caller supplies a bounded address reader and verifies the whole input
    hash separately. This function never changes kernel data.
    """
    binding = validate_display_bindings(profile)
    table = _address(binding['symbols']['display_vtable'], data=True)
    checked = {}
    for name, method in binding['methods'].items():
        address = table + method['slot']
        expected = _address(method['original'])
        actual = read_u32(address)
        if type(actual) is not int or actual != expected:
            raise ValueError(f'Display method mismatch: {name}')
        checked[name] = address
    return checked


def emit_display_layout(profile, name='ahv_display_firmware_layout'):
    if not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', name):
        raise ValueError('Invalid display layout C identifier')
    layout = validate_display_bindings(profile)['layout']
    lines = [f'static const AhvDisplayServiceLayout {name} = {{']
    lines += [f'    .{key} = {layout[key]:#x}u,' for key in LAYOUT_FIELDS]
    lines.append('    .global_surface_property = ' +
                 json.dumps(layout['global_surface_property']) + ',')
    return '\n'.join([*lines, '};', ''])


def emit_display_header(profile):
    binding = validate_display_bindings(profile)
    lines = ['/* Original ABI metadata, selected by exact kernel SHA-256. */',
             '#include "service.h"']
    for name in SYMBOLS:
        value = _address(binding['symbols'][name], name in DATA_SYMBOLS)
        lines.append(f'#define AHV_DISPLAY_{name.upper()} {value:#x}u')
    for name in SLOTS:
        lines.append(f'#define AHV_DISPLAY_SLOT_{name.upper()} '
                     f'{binding["slots"][name]:#x}u')
    iosurface = binding['layout']['global_surface_property'] == 'IOSurfaceIsGlobal'
    lines.append(f'#define AHV_DISPLAY_USES_IOSURFACE {int(iosurface)}')
    lines += [emit_display_layout(profile),
              '#define AHV_DISPLAY_LAYOUT (&ahv_display_firmware_layout)', '']
    return '\n'.join(lines)
