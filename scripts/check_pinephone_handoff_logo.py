#!/usr/bin/env python3
"""Host guards plus actual ARM handoff execution on generic QEMU virt.

This tests memory writes and the kernel-entry ABI, not PinePhone display hardware.
"""
import argparse
from pathlib import Path
import ctypes
import hashlib
import json
import socket
import struct
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
HERE = ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--candidate', type=Path, required=True)
parser.add_argument('--out', type=Path, required=True)
options = parser.parse_args()
CANDIDATE = options.candidate.resolve()
OUT = options.out.resolve()
OUT.mkdir(parents=True, exist_ok=False)
WIDTH, HEIGHT = 720, 1440
SIZE = WIDTH * HEIGHT * 4
FILL = b'\x35' * SIZE
logo = (CANDIDATE / 'applelogo-grey.bin').read_bytes()
report = json.loads((CANDIDATE / 'build-report.json').read_text())
expected = bytearray(b'\x00\x00\x00\xff' * (WIDTH * HEIGHT))
for y in range(320):
    for x in range(192):
        g = logo[(y // 2) * 96 + x // 2]
        struct.pack_into('<I', expected, ((560 + y) * 720 + 264 + x) * 4,
                         0xff000000 | g * 0x010101)

# The original C renderer, with synthetic input, invalid layout/hash and guards.
(OUT / 'host.c').write_text('#include "logo.h"\nint render(uint32_t *fb,uint32_t w,uint32_t h,uint32_t s,uint32_t n,const uint8_t *p,uint32_t hash){return draw_boot_logo(fb,w,h,s,n,p,hash);}\n')
subprocess.run(['cc', '-shared', '-fPIC', '-O2', '-Wall', '-Wextra', '-Werror',
                '-I', str(HERE), str(OUT / 'host.c'), '-o', str(OUT / 'host.so')], check=True)
lib = ctypes.CDLL(str(OUT / 'host.so'))
lib.render.argtypes = [ctypes.c_void_p, *([ctypes.c_uint32] * 4), ctypes.c_void_p, ctypes.c_uint32]
synthetic = bytes((x * 37 + 5) % 256 for x in range(len(logo)))
h = 2166136261
for x in synthetic:
    h = ((h ^ x) * 16777619) & 0xffffffff
pixels = (ctypes.c_ubyte * len(synthetic)).from_buffer_copy(synthetic)
buf = (ctypes.c_ubyte * (SIZE + 32)).from_buffer_copy(b'\xa5' * (SIZE + 32))
fb = ctypes.addressof(buf) + 16
for args in [(719, 1440, 2880, SIZE, h), (720, 1439, 2880, SIZE, h),
             (720, 1440, 2876, SIZE, h), (720, 1440, 2880, SIZE - 1, h),
             (720, 1440, 2880, SIZE, h ^ 1)]:
    assert lib.render(fb, *args[:4], pixels, args[4]) == 0
    assert bytes(buf) == b'\xa5' * (SIZE + 32)
assert lib.render(fb, WIDTH, HEIGHT, 2880, SIZE, pixels, h) == 1
assert bytes(buf)[:16] == bytes(buf)[-16:] == b'\xa5' * 16
data = bytes(buf)[16:-16]
for y in range(HEIGHT):
    for x in range(WIDTH):
        g = synthetic[((y - 560) // 2) * 96 + (x - 264) // 2] if 560 <= y < 880 and 264 <= x < 456 else 0
        assert struct.unpack_from('<I', data, (y * WIDTH + x) * 4)[0] == 0xff000000 | g * 0x010101

def asm(name, text, address):
    p = OUT / (name + '.S')
    p.write_text('.syntax unified\n.arm\n.global _start\n_start:\n' + text)
    subprocess.run(['clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-c', str(p), '-o', str(p.with_suffix('.o'))], check=True)
    subprocess.run(['ld.lld', '-Ttext=' + hex(address), '-e', '_start', '-o', str(p.with_suffix('.elf')), str(p.with_suffix('.o'))], check=True)
    subprocess.run(['llvm-objcopy', '-O', 'binary', str(p.with_suffix('.elf')), str(p.with_suffix('.bin'))], check=True)
    return p.with_suffix('.bin')

wrapper = asm('wrapper', 'cpsid if\nmov r1,#0\nmcr p15,0,r1,c1,c0,0\nisb\nldr r0,=0x43200000\nldr r1,=0x43000000\nbx r1\n', 0x40200000)
stub = asm('kernel-stub', 'ldr r1,=0x43300000\nstr r0,[r1]\nldr r2,=0x4c4f474f\nstr r2,[r1,#4]\ndsb sy\n1: b 1b\n', 0x500607ec)
desc = [0x42464841, 1, 64, 3, 0x47c00000, 0x3f5000, 720, 1440, 2880, 1,
        0x12000, 0x1000, 0x43000000, 0x10000, 0x430f0000, 0x10000]
args = [0x00040001, 0xc0000000, 0x50000000, 0x07400000, 0x506e0000,
        0x47c00000, report.get('video_display_mode', 0), 2880, 720, 1440, 32]
(OUT / 'args.bin').write_bytes(struct.pack('<11I', *args))
(OUT / 'framebuffer-seed.bin').write_bytes(FILL)
(OUT / 'descriptor.bin').write_bytes(struct.pack('<16I', *desc))
bad = desc.copy(); bad[6] = 719
(OUT / 'bad-descriptor.bin').write_bytes(struct.pack('<16I', *bad))
(OUT / 'bad-logo.bin').write_bytes(bytes([logo[0] ^ 1]) + logo[1:])

def execute(label, descriptor, asset, should_jump, should_draw):
    result = OUT / label
    result.mkdir()
    with tempfile.TemporaryDirectory(prefix='ahv-logo-qmp-') as tmp:
        sockpath = str(Path(tmp) / 'qmp')
        cmd = ['qemu-system-aarch64', '-M', 'virt', '-cpu', 'cortex-a15', '-m', '512M',
               '-display', 'none', '-serial', 'none', '-monitor', 'none', '-S',
               '-qmp', 'unix:' + sockpath + ',server=on,wait=off']
        for path, addr in [(wrapper, 0x40200000), (CANDIDATE / 'handoff.bin', 0x43000000),
                           (descriptor, 0x43200000), (OUT / 'args.bin', 0x50678000),
                           (asset, 0x43008000), (OUT / 'framebuffer-seed.bin', 0x47c00000),
                           (stub, 0x500607ec)]:
            cmd += ['-device', f'loader,file={path},addr={addr:#x},force-raw=on']
        cmd += ['-device', 'loader,addr=0x40200000,cpu-num=0']
        (result / 'command.json').write_text(json.dumps(cmd, indent=2))
        with (result / 'stderr.txt').open('wb') as err:
            proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=err)
            try:
                deadline = time.monotonic() + 10
                while not Path(sockpath).exists():
                    if proc.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError((result / 'stderr.txt').read_text())
                    time.sleep(.05)
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.settimeout(10); s.connect(sockpath)
                stream = s.makefile('rwb', buffering=0)
                json.loads(stream.readline())
                def qmp(command, **arguments):
                    stream.write((json.dumps({'execute': command, 'arguments': arguments}) + '\n').encode())
                    while True:
                        response = json.loads(stream.readline())
                        if 'error' in response: raise RuntimeError(response)
                        if 'return' in response: return response['return']
                qmp('qmp_capabilities'); qmp('cont')
                time.sleep(.5)
                qmp('stop')
                for address, size, filename in [(0x43300000, 8, 'entry.bin'), (0x47c00000, SIZE, 'scanout.bin')]:
                    qmp('pmemsave', val=address, size=size, filename=str(result / filename))
                qmp('quit'); proc.wait(timeout=5);stream.close();s.close()
                assert proc.returncode == 0
            finally:
                if proc.poll() is None: proc.kill(); proc.wait()
    entry = (result / 'entry.bin').read_bytes()
    assert entry == (struct.pack('<II', 0x50678000, 0x4c4f474f) if should_jump else bytes(8)), (label, entry.hex())
    scanout = (result / 'scanout.bin').read_bytes()
    assert scanout == (expected if should_draw else FILL), label
    return {'case': label, 'kernel_entry_reached': should_jump,
            'pixels_match': True, 'scanout_sha256': hashlib.sha256(scanout).hexdigest(), 'exit_code': 0}

results = [execute('actual-logo', OUT / 'descriptor.bin', CANDIDATE / 'applelogo-grey.bin', True, True),
           execute('corrupt-logo', OUT / 'descriptor.bin', OUT / 'bad-logo.bin', True, False),
           execute('invalid-descriptor', OUT / 'bad-descriptor.bin', CANDIDATE / 'applelogo-grey.bin', False, False)]
from PIL import Image
Image.frombytes('RGBA', (WIDTH, HEIGHT), bytes(expected), 'raw', 'BGRA').convert('RGB').save(OUT / 'preview.png')
summary = {'host_synthetic_pixels_and_guards': 'passed', 'host_invalid_cases': 5,
           'qemu_cases': results, 'physical_pinephone_executed': False,
           'limitations': 'Generic ARM CPU/memory execution; no physical DSI, U-Boot loading, or XNU execution.'}
(OUT / 'report.json').write_text(json.dumps(summary, indent=2) + '\n')
print(json.dumps(summary, indent=2))
