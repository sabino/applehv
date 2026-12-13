#!/usr/bin/env python3
"""Build an original A32 display-to-kernel entry; never uploads or executes."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff'
HANDOFF = ROOT / 'platform/baremetal/pinephone-a32-display-handoff'
RENDERER = ROOT / 'platform/common/framebuffer-console'


def validate_addresses(entry, bootargs):
    if (type(entry) is not int or type(bootargs) is not int or
            entry & 3 or bootargs & 4095 or
            not 0x50000000 <= entry < 0x57400000 or
            not 0x50000000 <= bootargs <= 0x573ff000):
        raise ValueError('Entry/page must be aligned inside the reviewed XNU arena')
    if bootargs <= entry < bootargs + 4096:
        raise ValueError('Entry overlaps the boot-argument page')


def build(out, entry, bootargs):
    validate_addresses(entry, bootargs)
    out=out.resolve();out.mkdir(parents=True,exist_ok=False)
    sources=(HANDOFF/'start.S', SOURCE/'enter.S', SOURCE/'main.c',
             HANDOFF/'handoff.c', RENDERER/'framebuffer_console.c')
    objects=[]
    for source in sources:
        obj=out/(source.stem+'.o')
        subprocess.run(['clang','--target=armv8a-none-eabi','-mcpu=cortex-a53',
                        '-marm','-mfloat-abi=soft','-mfpu=none','-ffreestanding',
                        '-fno-builtin','-fno-stack-protector','-O2','-Wall','-Wextra','-Werror',
                        '-I',str(HANDOFF),'-I',str(RENDERER),
                        f'-DKERNEL_ENTRY_PHYS={entry:#x}u',f'-DBOOTARGS_PHYS={bootargs:#x}u',
                        '-c',str(source),'-o',str(obj)],check=True,capture_output=True)
        objects.append(str(obj))
    elf=out/'a32-kernel-handoff.elf';image=out/'a32-kernel-handoff.bin'
    subprocess.run(['ld.lld','-T',str(HANDOFF/'link.ld'),'-o',str(elf),*objects],check=True,capture_output=True)
    assert not subprocess.check_output(['llvm-nm','-u',str(elf)]).strip()
    subprocess.run(['llvm-objcopy','-O','binary',str(elf),str(image)],check=True,capture_output=True)
    data=image.read_bytes();header=elf.read_bytes()
    if (header[:6] != b'\x7fELF\x01\x01' or struct.unpack_from('<H',header,18)[0]!=40 or
            struct.unpack_from('<I',header,24)[0]!=0x43000000 or
            not 0<len(data)<=0x10000 or len(data)%4):
        raise ValueError('Unexpected original handoff image')
    sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
    manifest={'schema_version':1,'kind':'original-display-kernel-handoff','physical_executed':False,
              'load_address':0x43000000,'entry_address':0x43000000,'kernel_entry':entry,
              'bootargs_address':bootargs,'image_size':len(data),'image_sha256':sha(image),
              'source_sha256':{str(p.relative_to(ROOT)):sha(p) for p in
                               (*sources,HANDOFF/'handoff.h',HANDOFF/'link.ld',RENDERER/'framebuffer_console.h',Path(__file__))}}
    (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    (out/'disassembly.txt').write_bytes(subprocess.check_output(['llvm-objdump','-d',str(elf)]))
    return manifest


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--kernel-entry',type=lambda s:int(s,0),required=True)
    parser.add_argument('--bootargs',type=lambda s:int(s,0),required=True)
    args=parser.parse_args()
    print(json.dumps(build(args.out,args.kernel_entry,args.bootargs),indent=2))
