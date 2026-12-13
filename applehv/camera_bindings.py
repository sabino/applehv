"""Exact-kernel camera contracts; numeric facts and hashes, no firmware bytes."""
import hashlib
import re

from applehv.kernel_entry import CONTRACTS

SYMBOLS = frozenset((
    'matching', 'wait_service', 'load_kext', 'allocate_class', 'create_loop',
    'create_gate', 'platform', 'set_property', 'create_timer', 'cancel_timer',
    'set_timer', 'descriptor_length', 'descriptor_map', 'mapping_address',
    'current_task', 'async_reference', 'async_result', 'provider_vtable'))
LAYOUT = frozenset((
    'iosurface', 'retain_slot', 'release_slot', 'lookup_slot',
    'surface_release_slot', 'lock_slot', 'unlock_slot', 'descriptor_slot',
    'prepare_slot', 'complete_slot', 'direction', 'lock_flags',
    'format_offset', 'bytes_offset', 'width_offset', 'height_offset',
    'stride_offset', 'run_action_slot', 'add_event_slot', 'remove_event_slot',
    'init_slot', 'stream_profile', 'frame_quarter_turns'))
HOOKS = frozenset(('capture', 'transfer', 'abort', 'unsupported', 'close'))
SENSOR_HOOKS = frozenset(('sensor_read', 'sensor_write'))


def validate_camera_bindings(profile):
    matches = [c for c in CONTRACTS.values() if
               c.kernel_sha256 == profile.get('kernel_sha256') and
               c.build == profile.get('build', c.build)]
    if len(matches) != 1:
        raise ValueError('Camera ABI requires an exact reviewed kernel hash')
    binding = profile.get('camera')
    hooks = HOOKS | SENSOR_HOOKS if matches[0].build == '7E18' else HOOKS
    if not isinstance(binding, dict) or set(binding) != {
            'version', 'policy', 'symbols', 'layout', 'hooks'} or \
            binding['version'] != 1 or type(binding['version']) is not int or \
            binding['policy'] != 'native-ov5640-h1-guarded-surfaces':
        raise ValueError('Incomplete or unknown camera contract')
    if any(not isinstance(binding[k], dict) for k in ('symbols', 'layout', 'hooks')) or \
            set(binding['symbols']) != SYMBOLS or set(binding['layout']) != LAYOUT or \
            set(binding['hooks']) != hooks:
        raise ValueError('Incomplete camera ABI')
    records = list(binding['symbols'].items())
    for name, hook in binding['hooks'].items():
        if not isinstance(hook, dict) or set(hook) != {'address', 'original'} or \
                not isinstance(hook['address'], str) or not re.fullmatch(
                r'0x[0-9a-f]{8}', hook['address']) or not (
                0xc0000000 <= int(hook['address'], 16) < 0xe0000000) or \
                int(hook['address'], 16) % 4:
            raise ValueError(f'Invalid camera method table: {name}')
        records.append((name, hook['original']))
    for name, record in records:
        if not isinstance(record, dict) or set(record) != {
                'address', 'state', 'prefix_bytes', 'prefix_sha256'} or \
                not isinstance(record['address'], str) or \
                not re.fullmatch(r'0x[0-9a-f]{8}', record['address']):
            raise ValueError(f'Invalid camera symbol: {name}')
        address = int(record['address'], 16)
        state = record['state']
        if not 0xc0000000 <= address < 0xe0000000 or not (
                state == 'thumb' and address & 1 or
                state in ('arm', 'data') and address % 4 == 0) or \
                (name == 'provider_vtable') != (state == 'data') or \
                type(record['prefix_bytes']) is not int or record['prefix_bytes'] != 16 or \
                not isinstance(record['prefix_sha256'], str) or \
                not re.fullmatch(r'[0-9a-f]{64}', record['prefix_sha256']):
            raise ValueError(f'Invalid camera symbol guard: {name}')
    layout = binding['layout']
    expected_stream = 1 if matches[0].build == '7E18' else 0
    expected_turns = 2 if matches[0].build == '7E18' else 3
    if any(type(v) is not int for v in layout.values()) or \
            layout['iosurface'] not in (0, 1) or layout['direction'] not in (1, 3) or \
            layout['lock_flags'] not in (0, 1) or layout['stream_profile'] != expected_stream or \
            layout['frame_quarter_turns'] != expected_turns:
        raise ValueError('Invalid surface access contract')
    for name, value in layout.items():
        if name.endswith('_slot') and (value % 4 or not 0x10 <= value <= 0x400) or \
                name.endswith('_offset') and (value % 4 or not 0x20 <= value < 0x100):
            raise ValueError(f'Invalid camera layout: {name}')
    if len({h['address'] for h in binding['hooks'].values()}) != len(hooks):
        raise ValueError('Camera method tables overlap')
    return binding


def verify_camera_prefixes(profile, read_virtual):
    binding = validate_camera_bindings(profile)
    records = list(binding['symbols'].items()) + [
        (name, hook['original']) for name, hook in binding['hooks'].items()]
    for name, record in records:
        address = int(record['address'], 16) & ~1
        data = read_virtual(address, record['prefix_bytes'])
        if len(data) != 16 or hashlib.sha256(data).hexdigest() != record['prefix_sha256']:
            raise ValueError(f'Camera prefix differs: {name} at {address:#x}')
    for name, hook in binding['hooks'].items():
        if read_virtual(int(hook['address'], 16), 4) != int(
                hook['original']['address'], 16).to_bytes(4, 'little'):
            raise ValueError(f'Camera method table differs: {name}')


def emit_camera_header(profile):
    binding = validate_camera_bindings(profile)
    lines = ['/* Generated camera ABI; exact original kernel selected and checked. */']
    lines += [f'#define AHV_CAMERA_{name.upper()} {int(record["address"], 16):#x}u'
              for name, record in sorted(binding['symbols'].items())]
    lines += [f'#define AHV_CAMERA_{name.upper()} {value:#x}u'
              for name, value in sorted(binding['layout'].items())]
    for name, hook in sorted(binding['hooks'].items()):
        lines += [f'#define AHV_CAMERA_{name.upper()}_HOOK {int(hook["address"], 16):#x}u',
                  f'#define AHV_CAMERA_{name.upper()}_ORIGINAL {int(hook["original"]["address"], 16):#x}u']
    return '\n'.join(lines) + '\n'
