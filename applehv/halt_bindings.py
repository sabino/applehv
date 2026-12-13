"""Exact-build final halt binding; original compatibility metadata only."""
import hashlib
import json
import re
from pathlib import Path
from applehv.kernel_entry import select_contract

TABLE=Path(__file__).resolve().parents[1]/'specs/guest/halt-bindings.json'

def validate_halt_bindings(p):
    if not isinstance(p,dict) or set(p)!={'build','kernel_sha256','images','symbols','policy','native_watchdog_enabled'}:
        raise ValueError('Incomplete halt binding profile')
    contract=select_contract(p['kernel_sha256'],p['build'])
    if contract.build!='7E18' or p['native_watchdog_enabled'] is not False or p['policy']!='stock-final-halt-after-bsd-unmount-drained-axp803-poweroff':
        raise ValueError('Unsupported halt lifecycle policy')
    if set(p['images'])!={'kernel','storage','policy'} or set(p['symbols'])!={'halt_restart','restart','drain'}:
        raise ValueError('Incomplete halt image or symbol guards')
    shapes={'kernel':(0xc0000000,8196096),'storage':(0xc0810000,65536),'policy':(0xc0830000,65536)}
    for name,(base,length) in shapes.items():
        s=p['images'][name]
        if set(s)!={'bytes','base','sha256'} or type(s['base']) is not int or type(s['bytes']) is not int or (s['base'],s['bytes'])!=(base,length) or not isinstance(s['sha256'],str) or not re.fullmatch('[0-9a-f]{64}',s['sha256']):
            raise ValueError(f'Invalid halt image guard: {name}')
    entries={'halt_restart':('kernel',0xc01967b9),'restart':('policy',0xc08345ed),'drain':('storage',0xc08102f9)}
    for name,(image,address) in entries.items():
        s=p['symbols'][name]
        if set(s)!={'image','address','prefix_sha256'} or type(s['address']) is not int or (s['image'],s['address'])!=(image,address) or not isinstance(s['prefix_sha256'],str) or not re.fullmatch('[0-9a-f]{64}',s['prefix_sha256']):
            raise ValueError(f'Invalid halt symbol guard: {name}')
    return p

def select_halt_bindings(kernel_sha256,build=None):
    contract=select_contract(kernel_sha256,build)
    table=json.loads(TABLE.read_text())
    if set(table)!={'version','profiles'} or type(table['version']) is not int or table['version']!=1:
        raise ValueError('Unknown halt binding table')
    if contract.build!='7E18' or set(table['profiles'])!={'7E18'}:
        raise ValueError('Native halt is reviewed only for 7E18')
    p=table['profiles']['7E18']
    if p['kernel_sha256']!=contract.kernel_sha256 or p['build']!=contract.build:
        raise ValueError('Halt binding identity differs')
    return validate_halt_bindings(p)

def verify_halt_images(p,kernel,storage,policy):
    """Before output creation, check full pinned images and callable prefixes.

    The storage/policy images are loaded separately from the flat kernel.
    Retaining both guards prevents a valid kernel from calling stale modules.
    """
    validate_halt_bindings(p)
    for name,blob in (('kernel',kernel),('storage',storage),('policy',policy)):
        spec=p['images'][name]
        if len(blob)!=spec['bytes'] or hashlib.sha256(blob).hexdigest()!=spec['sha256']:
            raise ValueError(f'Native halt {name} image differs')
    for name,spec in p['symbols'].items():
        blob={'kernel':kernel,'storage':storage,'policy':policy}[spec['image']]
        base=p['images'][spec['image']]['base']
        offset=(spec['address']&~1)-base
        prefix=blob[offset:offset+16]
        if len(prefix)!=16 or hashlib.sha256(prefix).hexdigest()!=spec['prefix_sha256']:
            raise ValueError(f'Native halt prefix differs: {name}')

def emit_halt_header(p):
    validate_halt_bindings(p)
    return ('#define AHV_NATIVE_POWEROFF 1\n'
            f'#define AHV_NATIVE_RESTART_ENTRY {p["symbols"]["restart"]["address"]:#x}\n'
            f'#define AHV_NATIVE_STORAGE_DRAIN {p["symbols"]["drain"]["address"]:#x}u\n')
