"""Prepare an isolated directory and a launch plan for an external QEMU fork.

This module does not execute QEMU, decrypt firmware, or produce a bootable image.
"""
from __future__ import annotations
import json
import os
import shlex
import shutil
from importlib.resources import files
from pathlib import Path
from .firmware import InputError, regular_file, sha256
from .manifest import load_manifest, verify_manifest, inventory_directory, inventory_file, ROLES

def lock_data() -> dict:
    return json.loads(files('applehv').joinpath('data/qemu-lock.json').read_text())

def property_path(path: Path) -> str:
    value=str(path.resolve())
    if (',' in value or any(ord(c)<32 for c in value)):
        raise InputError('QEMU property paths cannot contain commas or control characters')
    return value

def prepare_run(manifest_path: str | Path,run_dir: str | Path,qemu_path: str | Path,
                *,headless: bool=False,sysic_epoch: int | None=None) -> dict:
    if sysic_epoch is not None and (type(sysic_epoch) is not int or not 0<=sysic_epoch<=255):
        raise InputError('SYSIC epoch must be an integer from 0 through 255')
    data=load_manifest(manifest_path);verify_manifest(data)
    qemu=regular_file(qemu_path)
    if not os.access(qemu,os.X_OK):raise InputError('QEMU path is not executable')
    out=Path(run_dir).expanduser().absolute()
    if out.exists() or out.is_symlink():raise InputError('Run directory must not already exist')
    if not out.parent.is_dir():raise InputError('Run parent must already exist')
    property_path(out);property_path(qemu)
    # Keep the destination outside every source tree to prevent recursive copies.
    nand=Path(data['assets']['nand']['path']).resolve()
    if out.resolve()==nand or nand in out.resolve().parents:
        raise InputError('Run directory cannot be inside the source NAND tree')
    expected_bytes=sum(a['size_bytes'] for a in data['assets'].values())
    if shutil.disk_usage(out.parent).free<expected_bytes+64*1024**2:
        raise InputError('Insufficient free space for isolated input copies')
    out.mkdir(mode=0o700)
    try:
        copied={}
        for role in ROLES:
            a=data['assets'][role];target=out/(role if role=='nand' else role+'.bin')
            if role=='nand':
                shutil.copytree(a['path'],target)
                actual=inventory_directory(target)
            else:
                shutil.copyfile(a['path'],target);actual=inventory_file(target)
            if actual['sha256']!=a['sha256']:
                raise InputError(f'Copy verification failed for {role}')
            copied[role]=target
        machine=','.join(['iPod-Touch',f"bootrom={property_path(copied['bootrom'])}",
                         f"iboot={property_path(copied['iboot'])}",
                         f"nand={property_path(copied['nand'])}"])
        if sysic_epoch is not None:machine+=f',sysic-epoch={sysic_epoch}'
        argv=[str(qemu),'-M',machine,'-accel','tcg','-cpu','max','-m','1G',
              '-serial','stdio','-monitor','none','-nic','none',
              '-display','none' if headless else 'sdl','-d','unimp','-D',str(out/'qemu.log'),
              '-drive',f"if=pflash,format=raw,file={property_path(copied['nor'])}"]
        result={'schema_version':1,'state':'prepared-not-executed','machine':'n45ap',
                'sysic_epoch':sysic_epoch,
                'build_id':data['build_id'],'os_version':data['os_version'],
                'firmware_boot_tested':False,'entry':'iboot','acceleration':'tcg',
                'firmware_authenticity':'modified-or-unverified','qemu_binary_sha256':sha256(qemu),
                'reference_upstream_commit':lock_data()['commit'],
                'binary_corresponds_to_reference_commit':'not-verified',
                'argv':argv,'shell_preview':shlex.join(argv),'run_directory':str(out),
                'warnings':['Prepared command has not been exercised with Apple firmware.',
                'The historical recipe uses -cpu max; this does not establish ARM1176 fidelity.',
                'This fork allocates guest RAM explicitly; -m 1G is a recipe flag, not proof of guest RAM size.',
                'Direct NAND I/O is not protected by QEMU -snapshot; work copies are used instead.',
                'Isolation of input files is not a security sandbox for QEMU.']}
        (out/'source-manifest.json').write_text(json.dumps(data,indent=2)+'\n')
        (out/'launch-plan.json').write_text(json.dumps(result,indent=2)+'\n')
        (out/'run.sh').write_text('#!/bin/sh\nset -eu\n# Experimental local emulation, not a validated boot.\nexec '+shlex.join(argv)+'\n')
        # Not executable automatically: inspect it before choosing to run it.
        (out/'run.sh').chmod(0o600)
        return result
    except Exception as e:
        (out/'PREPARATION_FAILED.txt').write_text(str(e)+'\nNo launch should be attempted.\n')
        raise
