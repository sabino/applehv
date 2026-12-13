#!/usr/bin/env python3
"""Build the original C framebuffer UI as an offline interactive preview."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[1]
SOURCES=ROOT/'platform/baremetal/boot-selector'

def build(output, compiler='clang'):
    output=Path(output);output.mkdir(parents=True,exist_ok=False)
    wasm=output/'menu.wasm'
    exports=['preview_reset','preview_update','preview_frame','preview_selected','preview_seconds']
    command=[compiler,'--target=wasm32','-std=c17','-O2','-Wall','-Wextra','-Werror',
             '-ffreestanding','-fno-builtin','-nostdlib','-Wl,--no-entry',
             '-Wl,--export-memory','-Wl,--initial-memory=8388608','-Wl,--max-memory=8388608']
    command += ['-Wl,--export='+name for name in exports]
    command += [str(SOURCES/name) for name in ('menu.c','render.c','preview.c')]+['-o',str(wasm)]
    subprocess.run(command,check=True,capture_output=True)
    template=(SOURCES/'preview.html').read_text()
    (output/'index.html').write_text(template.replace('__WASM_BASE64__',base64.b64encode(wasm.read_bytes()).decode()))
    report={'schema_version':1,'kind':'original-C-framebuffer-preview',
            'wasm_sha256':hashlib.sha256(wasm.read_bytes()).hexdigest(),
            'sources':{name:hashlib.sha256((SOURCES/name).read_bytes()).hexdigest()
                       for name in ('menu.c','menu.h','render.c','preview.c','preview.html')},
            'countdown_seconds':12,'physical_executed':False,'boot_routing_executed':False}
    (output/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    return report

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--compiler',default='clang');a=p.parse_args();print(json.dumps(build(a.out,a.compiler),indent=2))
