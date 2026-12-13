"""Reviewed Z2 transport and object ABI facts; no controller firmware bytes."""
import hashlib
import re

from applehv.input_bindings import _identity, _symbol

ROLES = frozenset(('ack', 'short_ack', 'register_write', 'calibrate', 'execute',
                  'device_info', 'report_info', 'report_short', 'command_status',
                  'memread', 'long_ack', 'short_write', 'small_result',
                  'frame_length', 'frame_data', 'raw_pio', 'data_pio',
                  'raw_descriptor', 'data_descriptor', 'descriptor_core'))
LAYOUT = frozenset(('source_offset', 'source_owner_offset', 'ready_offset',
                    'state_offset', 'workloop_offset', 'client_lock_offset',
                    'clients_offset', 'client_stride', 'client_count',
                    'client_queue_offset', 'callback_slot', 'enable_slot',
                    'workloop_add_slot', 'reset_offset'))
SYMBOLS = frozenset(('normal_interrupt', 'create_interrupt', 'user_client_method',
                     'frame_consume', 'client_enqueue'))
TRANSPORT = frozenset(('text_begin', 'text_end', 'raw_min', 'raw_max',
                       'minimum_acks', 'upper_stack_word', 'exact_payload_callers'))
PROBES = frozenset(('ahv_z2_user_client_method_probe', 'ahv_z2_frame_consume_probe',
                    'ahv_z2_client_enqueue_probe'))
LOGICAL_METHODS = frozenset(('ahv_touch_spi_controller_start',
                            'ahv_touch_spi_check_config',
                            'ahv_touch_spi_transfer_entry',
                            'ahv_touch_spi_wrapper_entry',
                            'ahv_z2_logical_setup',
                            'ahv_z2_logical_supports_power',
                            'ahv_z2_logical_power', 'ahv_z2_logical_clock',
                            'ahv_z2_logical_select', 'ahv_z2_logical_download'))


def validate_touch_bindings(profile):
    _identity(profile)
    touch = profile.get('input', {}).get('touch')
    if not isinstance(touch, dict) or set(touch) != {
            'version', 'policy', 'symbols', 'layout', 'callers', 'transport',
            'entry_hooks', 'pointer_hooks', 'logical_spi', 'personality'}:
        raise ValueError('Incomplete or unknown native touch binding')
    if type(touch['version']) is not int or touch['version'] != 1 or touch['policy'] != 'z2-metadata-native-contact-frames':
        raise ValueError('Unsupported native touch policy')
    personality = touch['personality']
    if (not isinstance(personality, dict) or
            set(personality) != {'compatible', 'family_id', 'firmware_key'} or
            type(personality['family_id']) is not int or
            personality not in (
                dict(compatible='multi-touch,z2', family_id=81, firmware_key='Z2F51,1'),
                dict(compatible='multi-touch,n82', family_id=82, firmware_key='Z2F52,1'))):
        raise ValueError('Unsupported native Z2 personality')
    if set(touch['symbols']) != SYMBOLS:
        raise ValueError('Incomplete native touch symbols')
    for name, record in touch['symbols'].items():
        _symbol(record, name)
    if set(touch['layout']) != LAYOUT or any(type(v) is not int or v < 0 or v > 0x1000 for v in touch['layout'].values()):
        raise ValueError('Invalid native touch layout')
    if touch['layout']['client_count'] != 32 or touch['layout']['client_stride'] != 8:
        raise ValueError('Unsupported native touch client array')
    if set(touch['callers']) != ROLES:
        raise ValueError('Incomplete or unknown native touch caller role')
    for role, callers in touch['callers'].items():
        if not isinstance(callers, list) or len(callers) > 2 or (not callers and role not in ('raw_pio', 'data_pio', 'raw_descriptor', 'data_descriptor')):
            raise ValueError(f'Invalid native touch caller list: {role}')
        for record in callers:
            if set(record) != {'return_address', 'prefix_sha256'} or not re.fullmatch(r'0xc[0-9a-f]{7}', record['return_address']) or not re.fullmatch(r'[0-9a-f]{64}', record['prefix_sha256']):
                raise ValueError(f'Invalid native touch caller guard: {role}')
    t = touch['transport']
    if set(t) != TRANSPORT or any(type(t[k]) is not int for k in TRANSPORT - {'exact_payload_callers'}) or type(t['exact_payload_callers']) is not bool:
        raise ValueError('Invalid native touch transport metadata')
    if not (0xc0000000 <= t['text_begin'] < t['text_end'] < 0xe0000000 and 16 <= t['raw_min'] <= t['raw_max'] <= 65536 and t['raw_min'] % 4 == t['raw_max'] % 4 == 0 and t['upper_stack_word'] == 10 and 1 <= t['minimum_acks'] <= 4):
        raise ValueError('Unsupported native touch transfer bounds')
    for role, callers in touch['callers'].items():
        for record in callers:
            address = int(record['return_address'], 16)
            if role == 'descriptor_core':
                valid = bool(address & 1)
            else:
                valid = t['text_begin'] <= address < t['text_end'] and address % 4 == 0
            if not valid:
                raise ValueError(f'Native touch caller outside its reviewed text: {role}')
    for hook in touch['entry_hooks']:
        if set(hook) != {'original', 'target', 'kind'} or hook['kind'] not in ('thumb-observer', 'arm-observer', 'arm-replacement') or not re.fullmatch(r'ahv_[a-z0-9_]+', hook['target']):
            raise ValueError('Invalid native touch entry hook')
        _symbol(hook['original'], hook['target'])
        if hook['original']['state'] != hook['kind'].split('-')[0]:
            raise ValueError('Native touch entry hook instruction state differs')
    slots = set()
    for hook in touch['pointer_hooks']:
        if set(hook) != {'address', 'original', 'target'} or not re.fullmatch(r'0xc[0-9a-f]{7}', hook['address']) or int(hook['address'], 16) % 4 or not re.fullmatch(r'ahv_[a-z0-9_]+', hook['target']):
            raise ValueError('Invalid native touch pointer hook')
        if hook['address'] in slots:
            raise ValueError('Overlapping native touch pointer hooks')
        slots.add(hook['address'])
        _symbol(hook['original'], hook['target'])
    logical = touch['logical_spi']
    expected_entries = {'ahv_z2_logical_reset'} if logical is not None else {
        'ahv_touch_spi_transfer_entry', 'ahv_touch_spi_wrapper_entry',
        'ahv_touch_spi_enqueue_entry', 'ahv_z2_driver_setup_entry'}
    expected_pointers = PROBES | (LOGICAL_METHODS if logical is not None else set())
    if ({h['target'] for h in touch['entry_hooks']} != expected_entries or
            len(touch['entry_hooks']) != len(expected_entries) or
            {h['target'] for h in touch['pointer_hooks']} != expected_pointers or
            len(touch['pointer_hooks']) != len(expected_pointers)):
        raise ValueError('Incomplete native touch hook set')
    if logical is not None:
        if set(logical) != {'controller_vtable', 'nub_vtable', 'z2_vtable', 'publish'}:
            raise ValueError('Incomplete logical SPI binding')
        for name, record in logical.items():
            _symbol(record, name)
        if not t['exact_payload_callers'] or not all(touch['callers'][role] for role in (
                'raw_descriptor', 'data_descriptor', 'raw_pio', 'data_pio')):
            raise ValueError('Logical SPI requires exact opaque transfer callers')
    return touch


def verify_touch_prefixes(profile, read_virtual):
    touch = validate_touch_bindings(profile)
    symbols = list(touch['symbols'].items())
    symbols += [(h['target'], h['original']) for h in touch['entry_hooks'] + touch['pointer_hooks']]
    symbols += list((touch['logical_spi'] or {}).items())
    for name, record in symbols:
        raw = read_virtual(int(record['address'], 16) & ~1, 16)
        if len(raw) != 16 or hashlib.sha256(raw).hexdigest() != record['prefix_sha256']:
            raise ValueError(f'Native touch prefix differs: {name}')
    for role, callers in touch['callers'].items():
        for record in callers:
            raw = read_virtual((int(record['return_address'], 16) & ~1) - 8, 8)
            if len(raw) != 8 or hashlib.sha256(raw).hexdigest() != record['prefix_sha256']:
                raise ValueError(f'Native touch caller prefix differs: {role}')
    for hook in touch['pointer_hooks']:
        if read_virtual(int(hook['address'], 16), 4) != int(hook['original']['address'], 16).to_bytes(4, 'little'):
            raise ValueError(f'Native touch pointer differs: {hook["target"]}')


def emit_touch_header(profile):
    t = validate_touch_bindings(profile)
    lines = [f'#define AHV_Z2_LOGICAL_SPI {int(t["logical_spi"] is not None)}',
             f'#define AHV_Z2_FAMILY_ID {t["personality"]["family_id"]}u']
    for name, record in (t['symbols'] | (t['logical_spi'] or {})).items():
        lines.append(f'#define AHV_Z2_{name.upper()} {int(record["address"], 16):#x}u')
    for name, value in (t['layout'] | t['transport']).items():
        lines.append(f'#define AHV_Z2_{name.upper()} {int(value):#x}u')
    for name, callers in t['callers'].items():
        values = [int(r['return_address'], 16) for r in callers]
        expr = ' || '.join(f'(uintptr_t)(c) == {a:#x}u' for a in values) or '0'
        lines.append(f'#define AHV_Z2_IS_{name.upper()}(c) ({expr})')
        if len(values) == 1:
            lines.append(f'#define AHV_Z2_CALLER_{name.upper()} {values[0]:#x}u')
    # Only the legacy observer replays instructions. New logical SPI methods
    # are complete replacements and cannot fall through into Samsung MMIO.
    for hook in t['entry_hooks']:
        name = hook['target'].removeprefix('ahv_').removesuffix('_entry').upper()
        address = int(hook['original']['address'], 16)
        step = 8 if hook['kind'].startswith('arm-') else 4
        lines.append(f'#define AHV_{name}_RESUME {address + step:#x}')
    return '\n'.join(lines) + '\n'
