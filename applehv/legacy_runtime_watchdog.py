"""Disable only original legacy button-start watchdog stores for production.

The prepared mapping/publication stays intact for the final reset and panic
adapters. No Apple kernel or userland code is changed by this operation.
"""
import hashlib
import json
from pathlib import Path
import struct

TABLE = Path(__file__).resolve().parents[1] / 'specs/guest/4a102-runtime-watchdog-bindings.json'
ARM_NOP = 0xe320f000
STORES = {0xa81c: 0xe58500b4, 0xa824: 0xe58500b8, 0xa82c: 0xe58500b0}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def production_timer(profile, kernel, timer, *, table=None):
    spec = table or json.loads(TABLE.read_text())
    if (spec.get('version') != 1 or profile not in ('m68ap', 'n45ap') or
            spec.get('policy') != 'production-no-button-start-watchdog-arm'):
        raise ValueError('Unknown legacy production watchdog policy')
    binding = spec['profiles'][profile]
    if (len(kernel) != 6726500 or digest(kernel) != binding['kernel_sha256'] or
            len(timer) != 65536 or digest(timer) != binding['timer_sha256']):
        raise ValueError('Legacy production kernel/timer differs')
    begin, end = binding['owned_block']
    if (begin != 0xa814 or end != 0xa854 or
            digest(timer[begin:end]) != binding['owned_block_sha256'] or
            struct.unpack_from('<I', timer, 0xa83c)[0] != 0xe5805000):
        raise ValueError('Original watchdog mapping publication differs')
    result = bytearray(timer)
    changes = []
    for at, before in STORES.items():
        if struct.unpack_from('<I', timer, at)[0] != before:
            raise ValueError('Original button-start watchdog store differs')
        struct.pack_into('<I', result, at, ARM_NOP)
        changes.append(dict(offset=at, before=before, after=ARM_NOP))
    return bytes(result), changes
