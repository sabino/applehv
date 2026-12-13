"""Local artifact manifests and conservative integrity verification."""
from __future__ import annotations
import hashlib
import json
import re
from pathlib import Path
from .firmware import InputError, regular_file, sha256
ROLES=('bootrom','iboot','nor','nand')
# The N45AP 4A102 experiment with a 64 MiB data volume has 176,178 page files.
# Retain a finite bound above that measured layout.
MAX_TREE_FILES=200000

def inventory_directory(path: str | Path) -> dict:
    p=Path(path).expanduser()
    if p.is_symlink() or not p.is_dir():raise InputError(f'Expected a non-symlink directory: {p}')
    p=p.resolve();entries=[];size=0
    for item in sorted(p.rglob('*')):
        if item.is_symlink():raise InputError(f'Symlink in input tree: {item}')
        if item.is_dir():continue
        if not item.is_file():raise InputError(f'Non-regular entry: {item}')
        rel=item.relative_to(p).as_posix()
        if any(ord(c)<32 for c in rel):raise InputError('Control character in filename')
        n=item.stat().st_size;size+=n
        entries.append({'path':rel,'size_bytes':n,'sha256':sha256(item)})
        if len(entries)>MAX_TREE_FILES:raise InputError('Tree exceeds file-count policy')
    if not entries:raise InputError('NAND directory must not be empty')
    digest=hashlib.sha256(json.dumps(entries,sort_keys=True,separators=(',',':')).encode()).hexdigest()
    return {'kind':'directory','path':str(p),'sha256':digest,'size_bytes':size,'files':entries}

def inventory_file(path: str | Path) -> dict:
    p=regular_file(path)
    return {'kind':'file','path':str(p),'sha256':sha256(p),'size_bytes':p.stat().st_size}

def create_manifest(*,bootrom: str,iboot: str,nor: str,nand: str,
                    build_id: str,os_version: str) -> dict:
    for value in (build_id,os_version):
        if not re.fullmatch(r'[A-Za-z0-9._-]{1,64}',value):raise InputError('Invalid build/version label')
    return {'schema_version':1,'machine':'n45ap','product_type':'iPod1,1',
            'os_version':os_version,'build_id':build_id,'boot_stage':'iboot',
            'authenticity':'modified-or-unverified','boot_validated':False,
            'assets':{'bootrom':inventory_file(bootrom),'iboot':inventory_file(iboot),
                      'nor':inventory_file(nor),'nand':inventory_directory(nand)}}

def load_manifest(path: str | Path) -> dict:
    p=regular_file(path)
    if p.stat().st_size>32*1024**2:raise InputError('Manifest too large')
    try:data=json.loads(p.read_text())
    except (ValueError,UnicodeError) as e:raise InputError(f'Invalid manifest JSON: {e}') from e
    if not isinstance(data,dict) or type(data.get('schema_version')) is not int or data['schema_version']!=1:
        raise InputError('Unsupported manifest schema')
    if data.get('machine')!='n45ap' or data.get('product_type')!='iPod1,1':
        raise InputError('Only the N45AP integration recipe exists in this scaffold')
    if data.get('boot_stage')!='iboot':raise InputError('Only iBoot-entry planning is implemented')
    for field in ('build_id','os_version'):
        if not isinstance(data.get(field),str) or not re.fullmatch(r'[A-Za-z0-9._-]{1,64}',data[field]):
            raise InputError(f'Invalid {field}')
    if data.get('authenticity')!='modified-or-unverified' or data.get('boot_validated') is not False:
        raise InputError('This scaffold cannot accept strict-boot or validated-boot claims')
    if not isinstance(data.get('assets'),dict) or set(data['assets'])!=set(ROLES):
        raise InputError('Manifest must contain bootrom, iboot, nor and nand only')
    for role in ROLES:
        a=data['assets'][role]
        if not isinstance(a,dict) or a.get('kind')!=('directory' if role=='nand' else 'file'):
            raise InputError(f'Incorrect asset kind: {role}')
        if not isinstance(a.get('path'),str) or not Path(a['path']).is_absolute():
            raise InputError(f'Asset path must be absolute: {role}')
        if not re.fullmatch(r'[0-9a-f]{64}',str(a.get('sha256',''))):raise InputError('Invalid SHA-256')
        if type(a.get('size_bytes')) is not int or a['size_bytes']<0:raise InputError('Invalid size')
    return data

def verify_manifest(data: dict) -> dict:
    verified=[]
    for role in ROLES:
        expected=data['assets'][role]
        actual=inventory_directory(expected['path']) if role=='nand' else inventory_file(expected['path'])
        if actual['sha256']!=expected['sha256'] or actual['size_bytes']!=expected['size_bytes']:
            raise InputError(f'Integrity mismatch for {role}; original input changed')
        if role=='nand' and actual['files']!=expected.get('files'):
            raise InputError('NAND tree inventory mismatch')
        verified.append(role)
    return {'schema_version':1,'integrity_verified':True,'assets':verified,
            'apple_authenticity_verified':False,'boot_compatibility_verified':False}
