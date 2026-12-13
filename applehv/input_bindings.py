"""Exact-kernel ABI facts for the shared native HID and power adapters.

The table contains addresses, field offsets and hashes, never firmware bytes.
Prefix checks apply before a private flat image is patched. They do not replace
the original Mach-O content hash used by select_bindings.
"""
import hashlib
import re

from applehv.kernel_entry import CONTRACTS


INPUT_SYMBOLS = frozenset((
    'allocate_call', 'interval_deadline', 'enter_delayed', 'map_io',
    'map_device', 'uptime', 'log', 'panic', 'hid_event', 'button_vtable'))
POWER_SYMBOLS = frozenset((
    'factory', 'start', 'set_name', 'symbol_create', 'set_property',
    'boolean_false', 'external_connected', 'external_capable',
    'battery_present', 'is_charging', 'at_warning', 'at_critical',
    'current_capacity', 'max_capacity', 'amperage', 'voltage',
    'update_status', 'register_service', 'shutdown'))
INPUT_LAYOUT = frozenset((
    'button_object_bytes', 'button_count_offset', 'button_event_slot'))
USB_POLICY = dict(
    source_budget='explicit-owner-reviewed', limit_ma=900, monitor_ms=2000,
    current_register=0x35, current_mask=0xf0, current_before=0x10,
    current_after=0x20, bc_register=0x2c, bc_mask=1, bc_after=0,
    restore_order=['current', 'bc'], retry_restore=True,
    reapply_after_failure=False)


def _identity(profile):
    matches = [c for c in CONTRACTS.values()
               if c.kernel_sha256 == profile.get('kernel_sha256') and
               profile.get('build', c.build) == c.build]
    if len(matches) != 1:
        raise ValueError('Input ABI requires an exact reviewed kernel hash')
    return matches[0]


def _symbol(record, name):
    if not isinstance(record, dict) or set(record) != {
            'address', 'state', 'prefix_bytes', 'prefix_sha256'}:
        raise ValueError(f'Incomplete native input symbol: {name}')
    if (not isinstance(record['address'], str) or not re.fullmatch(
            r'0x[0-9a-f]{8}', record['address'])):
        raise ValueError(f'Malformed native input address: {name}')
    value, state = int(record['address'], 16), record['state']
    expected_data = name.endswith('_vtable') or name == 'boolean_false'
    valid = (state == 'data' and value % 4 == 0) if expected_data else (
        (state == 'arm' and value % 4 == 0) or
        (state == 'thumb' and value & 1))
    if not valid or not 0xc0000000 <= value < 0xe0000000:
        raise ValueError(f'Invalid native input instruction state: {name}')
    if (type(record['prefix_bytes']) is not int or record['prefix_bytes'] != 16 or
            not isinstance(record['prefix_sha256'], str) or
            not re.fullmatch(r'[0-9a-f]{64}', record['prefix_sha256'])):
        raise ValueError(f'Invalid native input prefix guard: {name}')
    return value


def validate_input_bindings(profile):
    """Validate the complete native button ABI before using any address."""
    contract = _identity(profile)
    binding = profile.get('input')
    if not isinstance(binding, dict) or set(binding) != {
            'version', 'policy', 'symbols', 'layout', 'hooks', 'touch',
            'image_prefixes', 'screenshot_chord'}:
        raise ValueError('Incomplete or unknown native input binding')
    if (type(binding['version']) is not int or binding['version'] != 1 or
            binding['policy'] != 'a64-polled-hid-exact-kernel-abi'):
        raise ValueError('Unsupported native input policy')
    expected_chord = 'home-power' if contract.build == '7E18' else 'home-ringer'
    if binding['screenshot_chord'] != expected_chord:
        raise ValueError('Screenshot chord differs from the exact build')
    if set(binding['symbols']) != INPUT_SYMBOLS:
        raise ValueError('Incomplete or unknown native input symbol')
    for name, record in binding['symbols'].items():
        _symbol(record, name)
    overrides = binding['image_prefixes']
    if not isinstance(overrides, dict):
        raise ValueError('Invalid native input derived-image guards')
    for image_sha, symbols in overrides.items():
        if (not re.fullmatch(r'[0-9a-f]{64}', image_sha) or
                not isinstance(symbols, dict) or set(symbols) != {'map_io'} or
                not re.fullmatch(r'[0-9a-f]{64}', symbols['map_io'])):
            raise ValueError('Invalid native input derived-image guard')
    layout = binding['layout']
    if set(layout) != INPUT_LAYOUT or any(
            type(value) is not int or value <= 0 or value % 4
            for value in layout.values()):
        raise ValueError('Invalid native input object layout')
    if not (layout['button_count_offset'] + 4 <= layout['button_object_bytes'] <= 0x200 and
            0x300 <= layout['button_event_slot'] < 0x400):
        raise ValueError('Native button field lies outside its object or table')
    if set(binding['hooks']) != {'button_start', 'button_state'}:
        raise ValueError('Incomplete or unknown native button hook')
    slots = []
    for name, hook in binding['hooks'].items():
        if (set(hook) != {'slot', 'original'} or type(hook['slot']) is not int or
                hook['slot'] % 4 or not 0x300 <= hook['slot'] < 0x400):
            raise ValueError(f'Invalid native button hook slot: {name}')
        _symbol(hook['original'], name)
        slots.append(hook['slot'])
    if len(set(slots + [layout['button_event_slot']])) != 3:
        raise ValueError('Native button methods overlap')
    return binding


def validate_power_bindings(profile):
    """Keep the OS ABI separate from the unchanged portable PMIC policy."""
    contract = _identity(profile)
    binding = profile.get('power')
    if not isinstance(binding, dict) or set(binding) != {
            'version', 'policy', 'symbols', 'release_slot', 'capacity_scale',
            'units', 'usb_input', 'shutdown_saved_register'}:
        raise ValueError('Incomplete or unknown native power binding')
    if (type(binding['version']) is not int or binding['version'] != 1 or
            binding['policy'] != 'iopm-percent-source-guarded-900ma'):
        raise ValueError('Unsupported native power policy')
    expected = POWER_SYMBOLS | ({'attach', 'detach'} if contract.build == '7E18' else set())
    if set(binding['symbols']) != expected:
        raise ValueError('Incomplete or unknown native power symbol')
    for name, record in binding['symbols'].items():
        _symbol(record, name)
    if (type(binding['release_slot']) is not int or
            binding['release_slot'] not in (0x14, 0x1c) or
            type(binding['capacity_scale']) is not int or
            binding['capacity_scale'] != 100 or binding['units'] != dict(
                current_capacity='percent', max_capacity='100',
                voltage='mV', amperage='signed-mA')):
        raise ValueError('Unsupported native power units or object ABI')
    if (type(binding['shutdown_saved_register']) is not int or
            binding['shutdown_saved_register'] not in (8, 11)):
        raise ValueError('Unsupported BSD shutdown prologue')
    if binding['usb_input'] != USB_POLICY or any(
            type(binding['usb_input'][key]) is not type(value)
            for key, value in USB_POLICY.items()):
        raise ValueError('Portable USB input guard policy changed')
    return binding


def verify_input_prefixes(profile, read_virtual, *, include_power=True,
                          kernel_image_sha256=None):
    """Check complete instruction/data guards in a private unpatched image."""
    binding = validate_input_bindings(profile)
    overrides = binding['image_prefixes'].get(kernel_image_sha256, {})
    records = list(binding['symbols'].items()) + [
        (name, hook['original']) for name, hook in binding['hooks'].items()]
    if include_power:
        records += list(validate_power_bindings(profile)['symbols'].items())
    for name, record in records:
        address = int(record['address'], 16) & ~1
        width = record['prefix_bytes']
        actual = read_virtual(address, width)
        if (len(actual) != width or
                hashlib.sha256(actual).hexdigest() != overrides.get(
                    name, record['prefix_sha256'])):
            raise ValueError(f'Native input/power prefix differs: {name} at {address:#x}')
    table = int(binding['symbols']['button_vtable']['address'], 16)
    for name, hook in binding['hooks'].items():
        if read_virtual(table + hook['slot'], 4) != int(
                hook['original']['address'], 16).to_bytes(4, 'little'):
            raise ValueError(f'Native button vtable guard differs: {name}')
    if read_virtual(table + binding['layout']['button_event_slot'], 4) != int(
            binding['symbols']['hid_event']['address'], 16).to_bytes(4, 'little'):
        raise ValueError('Native HID dispatch vtable guard differs')


def emit_input_header(profile):
    """Emit only reviewed numeric facts for one shared C implementation."""
    binding = validate_input_bindings(profile)
    power = validate_power_bindings(profile)
    lines = ['/* Generated ABI facts, selected by exact original kernel hash. */',
             '#define AHV_NATIVE_INPUT_BINDINGS 1',
             '#define AHV_INPUT_SCREENSHOT_MODE ' +
             ('1' if binding['screenshot_chord'] == 'home-power' else '0')]
    for prefix, section in (('AHV_INPUT_', binding), ('AHV_POWER_', power)):
        lines += [f'#define {prefix}{name.upper()} {int(record["address"], 16):#x}u'
                  for name, record in sorted(section['symbols'].items())]
    lines += [f'#define AHV_INPUT_{name.upper()} {value:#x}u'
              for name, value in sorted(binding['layout'].items())]
    lines += [f'#define AHV_POWER_RELEASE_SLOT {power["release_slot"]:#x}u',
              f'#define AHV_POWER_CAPACITY_SCALE {power["capacity_scale"]}u',
              f'#define AHV_POWER_SHUTDOWN_SAVED_REGISTER r{power["shutdown_saved_register"]}',
              '#define AHV_POWER_SHUTDOWN_RESUME ' +
              f'{(int(power["symbols"]["shutdown"]["address"], 16) + 4):#x}']
    from applehv.touch_bindings import emit_touch_header
    return '\n'.join(lines) + '\n' + emit_touch_header(profile)
