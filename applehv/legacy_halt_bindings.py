"""Guard the two accepted 4A102 final-halt routes and their own adapters."""
import hashlib
import json
from pathlib import Path
import struct
from applehv.kernel_entry import CONTRACTS
from scripts.patch_pinephone_xnu_psci_restart import thumb_branch

TABLE = Path(__file__).resolve().parents[1] / 'specs/guest/4a102-final-halt-bindings.json'
BASES = {'kernel': 0xc0000000, 'storage': 0xc0680000, 'timer': 0xc06d0000,
         'audio': 0xc06b0000}
ADDRESSES = {
    'm68ap': {'halt': 0xc014b8b1, 'restart': 0xc06d878d, 'drain': 0xc0680159,
              'rsb_byte': 0xc06dbc94, 'print': 0xc0020307,
              'bsd_boot': 0xc00fd58d, 'camera_boot': 0xc06b891c},
    'n45ap': {'halt': 0xc014b8b1, 'restart': 0xc06d878d, 'drain': 0xc06802c1,
              'rsb_byte': 0xc06dbc3c, 'print': 0xc0020307},
}


def verify_legacy_halt(profile, images, *, table=None):
    bindings = json.loads((Path(table) if table else TABLE).read_text())
    if (bindings.get('version') != 1 or bindings.get('slot') != [0x7c00, 0x8000] or
            profile not in ('m68ap', 'n45ap')):
        raise ValueError('Unknown legacy final-halt profile')
    spec = bindings['profiles'][profile]
    expected_images = {'kernel', 'storage', 'timer'} | ({'audio'} if profile == 'm68ap' else set())
    if (spec['build'] != '4A102' or spec['stock_kernel_sha256'] != CONTRACTS['4A102'].kernel_sha256 or
            set(spec['images']) != expected_images or set(images) != expected_images):
        raise ValueError('Legacy halt requires the exact 4A102 binding')
    for name, record in spec['images'].items():
        if (len(images[name]) != record['bytes'] or
                hashlib.sha256(images[name]).hexdigest() != record['sha256']):
            raise ValueError('Legacy halt image differs: ' + name)
    if (set(spec['symbols']) != set(ADDRESSES[profile]) or
            any(spec['symbols'][name]['address'] != address for name, address
                in ADDRESSES[profile].items())):
        raise ValueError('Legacy halt ABI or instruction state differs')
    for name, record in spec['symbols'].items():
        offset = (record['address'] & ~1) - BASES[record['image']]
        data = images[record['image']][offset:offset + 16]
        if len(data) != 16 or hashlib.sha256(data).hexdigest() != record['prefix_sha256']:
            raise ValueError('Legacy halt callable prefix differs: ' + name)
    halt = spec['symbols']['halt']['address'] & ~1
    if images['kernel'][halt - BASES['kernel']:halt - BASES['kernel'] + 4] != thumb_branch(
            halt, spec['symbols']['restart']['address']):
        raise ValueError('Legacy halt dispatcher branch differs')
    if any(images['timer'][0x7c00:0x8000]):
        raise ValueError('Legacy halt slot is occupied')
    if profile == 'm68ap':
        if (hashlib.sha256(images['kernel'][0xfd58c:0xfd594]).hexdigest() !=
                spec['bsd_prologue_sha256']):
            raise ValueError('Legacy BSD entry stack contract differs')
    for key in ('rsb_pointer', 'pio_pointer'):
        offset = spec[key] - BASES['timer']
        if offset & 3 or not 0x9400 <= offset < 65536 or struct.unpack_from('<I', images['timer'], offset)[0]:
            raise ValueError('Legacy input mapping pointer differs')
    return spec


def halt_header(spec):
    values = {name: spec['symbols'][symbol]['address'] for name, symbol in (
        ('AHV_LEGACY_DRAIN', 'drain'), ('AHV_LEGACY_RSB_BYTE', 'rsb_byte'),
        ('AHV_LEGACY_PRINT', 'print'))}
    values.update(AHV_LEGACY_PIO=spec['pio_pointer'], AHV_LEGACY_RSB=spec['rsb_pointer'])
    if 'camera_boot' in spec['symbols']:
        values['AHV_LEGACY_CAMERA_BOOT'] = spec['symbols']['camera_boot']['address']
    return ''.join(f'#define {key} {value:#x}u\n' for key, value in values.items())
