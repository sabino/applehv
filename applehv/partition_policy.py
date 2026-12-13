"""Exact-build ABI facts for the original root-child write restriction.

This emits only original shim parameters. It does not modify a kernel or media.
The caller checks the complete stock kernel hash and recorded callsite hash
before linking a private continuation and entering the shim with B.W.
"""
import re

from .kernel_entry import CONTRACTS


FIELDS = frozenset(('instruction_state', 'instantiate_media_address',
    'hook_address', 'resume_address', 'displaced_bytes', 'displaced_sha256',
    'media_init_call_address', 'media_init_register', 'media_init_slot',
    'provider_writable_slot', 'partition_id_stack_offset',
    'writable_stack_offset', 'writable_register', 'replay_assignment'))


def validate_partition_policy(profile):
    build = profile.get('build')
    if (not isinstance(build, str) or build not in CONTRACTS or
            profile.get('kernel_sha256') != CONTRACTS[build].kernel_sha256):
        raise ValueError('Partition policy requires an exact reviewed kernel')
    policy = profile.get('partition_policy')
    if not isinstance(policy, dict) or set(policy) != FIELDS:
        raise ValueError('Incomplete or unknown partition policy binding')
    if (policy['instruction_state'] != 'thumb' or
            type(policy['displaced_bytes']) is not int or policy['displaced_bytes'] != 4):
        raise ValueError('Partition policy requires a four-byte Thumb B.W site')
    addresses = {}
    for key in ('instantiate_media_address', 'hook_address', 'resume_address',
                'media_init_call_address'):
        value = policy[key]
        if not isinstance(value, str) or not re.fullmatch(r'0x[0-9a-f]{8}', value):
            raise ValueError('Partition callsites must be canonical addresses')
        address = int(value, 16)
        if not 0xc0000000 <= address < 0xe0000000 or address % 2:
            raise ValueError('Partition callsites must be aligned kernel addresses')
        addresses[key] = address
    if (addresses['resume_address'] != addresses['hook_address'] + 4 or
            not addresses['instantiate_media_address'] < addresses['hook_address']
            < addresses['resume_address'] <= addresses['media_init_call_address']):
        raise ValueError('Inconsistent partition callsite ordering')
    digest = policy['displaced_sha256']
    if not isinstance(digest, str) or not re.fullmatch(r'[0-9a-f]{64}', digest):
        raise ValueError('Partition callsite requires a SHA-256 guard')
    for key in ('media_init_slot', 'provider_writable_slot',
                'partition_id_stack_offset', 'writable_stack_offset'):
        value = policy[key]
        maximum = 0x400 if key.endswith('_slot') else 0x100
        if type(value) is not int or value < 0 or value % 4 or value >= maximum:
            raise ValueError('Partition ABI offsets must be bounded aligned integers')
    if (policy['writable_stack_offset'] != 0x14 or
            policy['partition_id_stack_offset'] < 0x20):
        raise ValueError('Partition writable argument overlaps another field')
    replay = policy['replay_assignment']
    if (not isinstance(replay, dict) or
            set(replay) != {'destination', 'source', 'sets_flags'} or
            type(replay['sets_flags']) is not bool):
        raise ValueError('Invalid displaced assignment metadata')
    # These are the two observed assignment contracts, not arbitrary assembly.
    geometry = (policy['partition_id_stack_offset'], policy['writable_register'],
                replay['destination'], replay['source'], replay['sets_flags'],
                policy['media_init_register'], policy['media_init_slot'],
                policy['provider_writable_slot'])
    expected = {'4A102': (0x28, 'r0', 'r0', 'r4', True, 'r8', 0x38c, 0x380),
                '7E18': (0x34, 'r8', 'r2', 'r8', False, 'r11', 0x398, 0x38c)}
    if geometry != expected[build]:
        raise ValueError('Partition ABI does not match the reviewed build')
    return policy


def emit_partition_policy_header(profile):
    policy = validate_partition_policy(profile)
    replay = policy['replay_assignment']
    macros = {
        'AHV_PARTITION_ID_STACK_OFFSET': f"0x{policy['partition_id_stack_offset']:x}",
        'AHV_PARTITION_WRITABLE_STACK_OFFSET': f"0x{policy['writable_stack_offset']:x}",
        'AHV_PARTITION_WRITABLE_REGISTER': policy['writable_register'],
        'AHV_PARTITION_REPLAY_DESTINATION': replay['destination'],
        'AHV_PARTITION_REPLAY_SOURCE': replay['source'],
        'AHV_PARTITION_REPLAY_SETS_FLAGS': str(int(replay['sets_flags'])),
    }
    lines = ['/* Original generated partition-policy ABI metadata. */']
    lines += [f'#define {name} {value}' for name, value in macros.items()]
    return '\n'.join(lines) + '\n'
