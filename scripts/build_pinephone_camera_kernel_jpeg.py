#!/usr/bin/env python3
"""Build the original kernel JPEG endpoint; no Apple userland modification."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from applehv.camera_bindings import emit_camera_header, verify_camera_prefixes
from applehv.camera_kernel_jpeg_bindings import verify_kernel_jpeg_bindings, emit_kernel_jpeg_header
from applehv.native_bindings import select_bindings

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def build(out, stock_kernel, flat_kernel, base=0xc0818000, limit=0xc0820000):
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT/'work').resolve()):
        raise ValueError('Output must be a new directory under work/')
    if base % 4096 or not 0xc0000000 <= base < limit <= 0xe0000000 or limit-base > 32768:
        raise ValueError('Kernel JPEG requires a bounded, reviewed kernel slot')
    profile = select_bindings(sha(stock_kernel))
    flat = Path(flat_kernel).read_bytes()
    def read(address,length):
        offset=address-0xc0000000
        if offset < 0 or offset+length > len(flat):return b''
        return flat[offset:offset+length]
    verify_camera_prefixes(profile,read)
    spec = ROOT/'specs/guest/7e18-camera-kernel-jpeg.json'
    contract = verify_kernel_jpeg_bindings(json.loads(spec.read_text()),profile,read)
    source = ROOT/'platform/native/pinephone-xnu-input'
    names = ('camera_kernel_jpeg_iokit.c','camera_kernel_jpeg_bridge.c','camera_kernel_jpeg.c')
    headers = ('camera_kernel_jpeg_bridge.h','camera_kernel_jpeg.h','camera_still.h',
               'camera_preview.h','camera_backend.h','camera_bridge.h')
    hashes = {name:sha(source/name) for name in names+headers}
    input_hashes = {str(Path(p).resolve()):sha(p) for p in (stock_kernel,flat_kernel,spec)}
    out.mkdir(parents=True)
    (out/'camera_abi.h').write_text(emit_camera_header(profile))
    (out/'camera_kernel_jpeg_abi.h').write_text(emit_kernel_jpeg_header(contract))
    flags = ['--target=armv8a-none-eabi','-mcpu=cortex-a53','-marm','-mfloat-abi=soft',
        '-mfpu=none','-ffixed-r9','-ffreestanding','-fno-builtin','-fno-stack-protector',
        '-fno-pic','-fno-unwind-tables','-Os','-ffunction-sections','-fdata-sections',
        '-Wall','-Wextra','-Werror','-I',str(source),'-I',str(out)]
    objects = []
    for name in names:
        obj = out/(name+'.o')
        subprocess.run(['clang',*flags,'-c',source/name,'-o',obj],check=True)
        objects.append(obj)
    ld = out/'jpeg.ld'
    ld.write_text(f'SECTIONS {{ . = {base:#x}; .text : {{ *(.text*) *(.rodata*) '
        '*(.data*) *(.bss*) } jpeg_end = .; /DISCARD/ : { *(.ARM.exidx*) '
        '*(.ARM.extab*) *(.comment*) } }\n'+
        f'ASSERT(jpeg_end <= {limit:#x}, "kernel JPEG overflow")\n')
    elf = out/'jpeg.elf'
    subprocess.run(['ld.lld','--gc-sections','--undefined=ahv_camera_kernel_jpeg_shutdown',
        '-T',ld,'--entry=ahv_camera_kernel_jpeg_configure',*objects,'-o',elf],check=True)
    if subprocess.check_output(['llvm-nm','-u',elf]).strip():
        raise RuntimeError('Unresolved kernel JPEG symbols')
    symbols = {p[2]:int(p[0],16) for line in subprocess.check_output(
        ['llvm-nm','-an',elf],text=True).splitlines() if len(p:=line.split())==3}
    binary = out/'jpeg.bin'
    subprocess.run(['llvm-objcopy','-O','binary',elf,binary],check=True)
    if hashes != {name:sha(source/name) for name in names+headers} or \
            input_hashes != {str(Path(p).resolve()):sha(p) for p in (stock_kernel,flat_kernel,spec)}:
        raise RuntimeError('Kernel JPEG inputs changed during build')
    report = dict(passed=True,build=profile['build'],kernel_sha256=profile['kernel_sha256'],
        flat_kernel_sha256=sha(flat_kernel),contract_sha256=sha(spec),base=hex(base),limit=hex(limit),
        bytes=binary.stat().st_size,sha256=sha(binary),source_sha256=hashes,
        entry=hex(symbols['ahv_camera_kernel_jpeg_configure']),
        shutdown_entry=hex(symbols['ahv_camera_kernel_jpeg_shutdown']),
        kernel_method_data_words=4,apple_userland_words_modified=0,signature_checks_modified=False,
        controller_started=False,hardware_executed=False,
        output='baseline JPEG in caller-owned compressed IOSurface plus byte count',
        decoder_supported=False)
    (out/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    return report

if __name__=='__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    for name in ('out','stock-kernel','flat-kernel'):ap.add_argument('--'+name,type=Path,required=True)
    for name,default in (('base',0xc0818000),('limit',0xc0820000)):
        ap.add_argument('--'+name,type=lambda x:int(x,0),default=default)
    a = ap.parse_args()
    print(json.dumps(build(a.out,a.stock_kernel,a.flat_kernel,a.base,a.limit),indent=2))
