#!/usr/bin/env python3
"""Cross-build a QEMU-virt AArch64 capability probe. This does NOT target PinePhone."""
from pathlib import Path
import shutil
import subprocess
import sys
ROOT=Path(__file__).resolve().parents[1]
def main():
    clang=shutil.which('clang');lld=shutil.which('ld.lld')
    if not clang or not lld:
        print('clang and ld.lld are required; nothing was installed.',file=sys.stderr);return 2
    out=ROOT/'build'/'el2-probe';out.mkdir(parents=True,exist_ok=True)
    src=ROOT/'platform'/'baremetal'/'qemu-virt'
    common=[clang,'--target=aarch64-none-elf','-mcpu=cortex-a53','-ffreestanding',
            '-fno-stack-protector','-fno-pic','-mgeneral-regs-only','-O2','-Wall','-Wextra','-Werror']
    for name in ('start.S','probe.c'):
        subprocess.run(common+['-c',str(src/name),'-o',str(out/(name+'.o'))],check=True)
    subprocess.run([lld,'-T',str(src/'link.ld'),'-o',str(out/'probe.elf'),
                    str(out/'start.S.o'),str(out/'probe.c.o')],check=True)
    print(out/'probe.elf');print('Cross-build only. No QEMU, PinePhone or Apple guest executed.')
    return 0
if __name__=='__main__':
    try:raise SystemExit(main())
    except subprocess.CalledProcessError as e:raise SystemExit(e.returncode)
