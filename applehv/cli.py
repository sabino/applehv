"""CLI for the research scaffold. No tool action silently boots or flashes a device."""
from __future__ import annotations
import argparse
import json
import os
import platform
import shutil
import sys
from importlib.resources import files
from pathlib import Path
from . import __version__
from .firmware import InputError, inspect_ipsw, inspect_8900, inspect_img3, inspect_macho, make_fixture
from .manifest import create_manifest, load_manifest, verify_manifest
from .qemu import prepare_run
from .trace import compare

def doctor() -> dict:
    return {'schema_version':1,'tool_version':__version__,'host_system':platform.system(),
            'host_architecture':platform.machine(),'python_version':platform.python_version(),
            'tools':{x:shutil.which(x) for x in ('cc','cmake','git','clang','ld.lld','qemu-system-arm','qemu-system-aarch64')},
            'kvm_node_present':Path('/dev/kvm').exists(),
            'arm_el1_32bit':'not-probed-use-native-host-probe',
            'apple_guest_boot':'not-implemented-in-scaffold','baremetal':'probe-source-only'}

def parser() -> argparse.ArgumentParser:
    p=argparse.ArgumentParser(prog='applehv',description=__doc__)
    p.add_argument('--version',action='version',version=__version__)
    sub=p.add_subparsers(dest='command',required=True)
    sub.add_parser('doctor',help='Report host tools without changing the system')
    sub.add_parser('machines',help='List research targets, not a supported-firmware claim')
    for name in ('inspect-ipsw','inspect-8900','inspect-img3','inspect-macho'):
        q=sub.add_parser(name);q.add_argument('path');q.add_argument('--output')
    q=sub.add_parser('fixture');q.add_argument('--out',required=True)
    q=sub.add_parser('manifest-create',help='Hash already-prepared local artifacts; no decryption')
    for name in ('bootrom','iboot','nor','nand','build-id','os-version'):
        q.add_argument('--'+name,required=True)
    q.add_argument('--output')
    q=sub.add_parser('manifest-verify');q.add_argument('manifest')
    q=sub.add_parser('prepare-run',help='Copy local inputs and write an experimental QEMU launch plan')
    q.add_argument('manifest');q.add_argument('--run-dir',required=True);q.add_argument('--qemu',required=True)
    q.add_argument('--headless',action='store_true')
    q.add_argument('--sysic-epoch',type=int,help='Explicit startup ID byte; requires the local QEMU SYSIC extension')
    q=sub.add_parser('compare-traces');q.add_argument('left');q.add_argument('right')
    return p

def main(argv: list[str] | None=None) -> int:
    args=parser().parse_args(argv)
    try:
        if args.command=='doctor':result=doctor()
        elif args.command=='machines':result=json.loads(files('applehv').joinpath('data/machines.json').read_text())
        elif args.command=='inspect-ipsw':result=inspect_ipsw(args.path)
        elif args.command=='inspect-8900':result=inspect_8900(args.path)
        elif args.command=='inspect-img3':result=inspect_img3(args.path)
        elif args.command=='inspect-macho':result=inspect_macho(args.path)
        elif args.command=='fixture':result=make_fixture(args.out)
        elif args.command=='manifest-create':
            result=create_manifest(bootrom=args.bootrom,iboot=args.iboot,nor=args.nor,nand=args.nand,
                                   build_id=args.build_id,os_version=args.os_version)
        elif args.command=='manifest-verify':result=verify_manifest(load_manifest(args.manifest))
        elif args.command=='prepare-run':
            result=prepare_run(args.manifest,args.run_dir,args.qemu,headless=args.headless,sysic_epoch=args.sysic_epoch)
        elif args.command=='compare-traces':result=compare(args.left,args.right)
        else:raise InputError('Unknown command')
        encoded=json.dumps(result,indent=2,sort_keys=True,ensure_ascii=True)+'\n'
        out=getattr(args,'output',None)
        if out:
            # Never silently replace an existing evidence record.
            with Path(out).open('x',encoding='utf-8') as f:f.write(encoded)
        else:sys.stdout.write(encoded)
        return 1 if args.command=='compare-traces' and not result['equal'] else 0
    except (InputError,OSError,ValueError,KeyError,TypeError) as e:
        print(json.dumps({'error':str(e),'command':args.command}),file=sys.stderr)
        return 2
