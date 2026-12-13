#!/usr/bin/env python3
"""Run the original A32 RAM-copy display backend, without XNU or physical hardware."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time

from run_pinephone_a32_irq_probe import image_valid
from check_pinephone_framebuffer import synthetic_fdt

ROOT = Path(__file__).resolve().parents[1]
ENTRY = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'
PROBE = ROOT / 'platform/baremetal/pinephone-display-probe/probe.c'
CORE = ROOT / 'platform/native/pinephone-xnu-display'


def serial_valid(text):
    lines = text.splitlines()
    return (lines.count('NATIVE_DISPLAY_A32_BEGIN') == 1 and
            lines.count('NATIVE_DISPLAY_A32_PASS') == 1 and
            lines.index('NATIVE_DISPLAY_A32_BEGIN') < lines.index('NATIVE_DISPLAY_A32_PASS') and
            not any('FAIL' in s or 'FAULT' in s for s in lines))


def frame_valid(data):
    match = re.match(rb'P6\s+320\s+480\s+255\s', data)
    if not match:
        return False
    pixels = data[match.end():]
    top = bytes((255, 0, 0)) * 160 + bytes((0, 255, 0)) * 160
    bottom = bytes((0, 0, 255)) * 160 + bytes((255, 255, 255)) * 160
    return pixels == top * 240 + bottom * 240


def run(qemu, out):
    qemu = Path(qemu).resolve(strict=True)
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
    sources = [PROBE, CORE / 'display.c', CORE / 'display.h',
               ENTRY / 'start.S', ENTRY / 'a32.S', ENTRY / 'link.ld', ENTRY / 'a32.ld',
               Path(__file__).resolve(),
               ROOT / 'scripts/run_pinephone_a32_irq_probe.py',
               ROOT / 'scripts/check_pinephone_framebuffer.py']
    report = {'schema_version': 1, 'passed': False, 'apple_executed': False,
              'physical_pinephone_executed': False, 'xnu_service_integrated': False,
              'panel_or_vsync_validated': False, 'commands': [],
              'source_sha256': {str(p.relative_to(ROOT)): sha(p) for p in sources},
              'qemu_sha256': sha(qemu)}

    def command(args):
        argv = [str(x) for x in args]
        report['commands'].append(argv)
        return subprocess.run(argv, cwd=out, check=True, capture_output=True,
                              text=True).stdout

    try:
        tools = {n: shutil.which(n) for n in
                 ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-nm', 'llvm-objdump')}
        if not all(tools.values()):
            raise RuntimeError('clang/lld and LLVM inspection tools required')
        flags = ['-mcpu=cortex-a53', '-ffreestanding', '-fno-builtin', '-fno-pic',
                 '-fno-stack-protector', '-O2', '-Wall', '-Wextra', '-Werror']
        objects = []
        for source in [ENTRY / 'a32.S', PROBE, CORE / 'display.c']:
            obj = out / (source.name + '.o')
            command([tools['clang'], '--target=armv8a-none-eabi',
                     '-marm' if source.suffix == '.S' else '-mthumb',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', *flags,
                     '-I', CORE, '-c', source, '-o', obj])
            objects.append(obj)
        command([tools['ld.lld'], '-T', ENTRY / 'a32.ld', '-o', out / 'a32.elf',
                 *objects])
        if command([tools['llvm-nm'], '-u', out / 'a32.elf']).strip():
            raise RuntimeError('unresolved A32 symbol')
        (out / 'a32.dis').write_text(command([tools['llvm-objdump'], '-d', out / 'a32.elf']))
        command([tools['llvm-objcopy'], '-O', 'binary', out / 'a32.elf', out / 'a32.bin'])
        (out / 'blob.S').write_text('.section .a32_blob, "a"\n.incbin "a32.bin"\n')
        for name, source in [('start', ENTRY / 'start.S'), ('blob', out / 'blob.S')]:
            command([tools['clang'], '--target=aarch64-none-elf', *flags, '-c', source,
                     '-o', out / (name + '.o')])
        command([tools['ld.lld'], '-T', ENTRY / 'link.ld', '-o', out / 'probe.elf',
                 out / 'start.o', out / 'blob.o'])
        command([tools['llvm-objcopy'], '-O', 'binary', out / 'probe.elf', out / 'Image'])
        if not image_valid((out / 'Image').read_bytes()):
            raise RuntimeError('invalid Image header')
        report['image_sha256'] = sha(out / 'Image')
        report['a32_sha256'] = sha(out / 'a32.bin')
        dtb = synthetic_fdt(out, 512)
        with tempfile.TemporaryDirectory(prefix='ahv-display-') as temp:
            qmp_path = Path(temp) / 'qmp'
            argv = [str(qemu), '-M', 'applehv-pinephone-contract,virtualization=on,'
                    'secure=off,gic-version=2,framebuffer=on', '-cpu', 'cortex-a53',
                    '-accel', 'tcg', '-smp', '1', '-m', '512M', '-display', 'none',
                    '-serial', 'null', '-serial', 'file:uart0.txt', '-monitor', 'none',
                    '-nic', 'none', '-no-reboot', '-kernel', str(out / 'Image'),
                    '-dtb', str(dtb), '-qmp', f'unix:{qmp_path},server=on,wait=off']
            report['commands'].append(argv)
            with (out / 'stdout.txt').open('wb') as stdout, (out / 'stderr.txt').open('wb') as stderr:
                proc = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
                try:
                    deadline = time.monotonic() + 10
                    serial = ''
                    while proc.poll() is None and time.monotonic() < deadline:
                        serial = ((out / 'uart0.txt').read_text() if
                                  (out / 'uart0.txt').exists() else '')
                        if 'PASS' in serial or 'FAIL' in serial or 'FAULT' in serial:
                            break
                        time.sleep(.02)
                    if not serial_valid(serial):
                        raise RuntimeError('A32 diagnostic failed or timed out')
                    with socket.socket(socket.AF_UNIX) as sock:
                        sock.settimeout(3)
                        sock.connect(str(qmp_path))
                        with sock.makefile('rwb', buffering=0) as stream:
                            json.loads(stream.readline())
                            def qmp(name, arguments=None):
                                req = {'execute': name}
                                if arguments is not None:
                                    req['arguments'] = arguments
                                stream.write((json.dumps(req) + '\n').encode())
                                while True:
                                    result = json.loads(stream.readline())
                                    if 'error' in result:
                                        raise RuntimeError(result)
                                    if 'return' in result:
                                        return result['return']
                            qmp('qmp_capabilities')
                            qmp('stop')
                            qmp('screendump', {'filename': str(out / 'screen.ppm')})
                            qmp('quit')
                    proc.wait(timeout=3)
                    report['qemu_exit_code'] = proc.returncode
                    report['screen_sha256'] = sha(out / 'screen.ppm')
                    report['uart_sha256'] = sha(out / 'uart0.txt')
                    report['serial_valid'] = serial_valid(serial)
                    report['all_pixels_valid'] = frame_valid((out / 'screen.ppm').read_bytes())
                    report['passed'] = report['all_pixels_valid'] and proc.returncode == 0
                finally:
                    if proc.poll() is None:
                        proc.terminate()
                        try:
                            proc.wait(timeout=3)
                        except subprocess.TimeoutExpired:
                            proc.kill()
                            proc.wait()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        report['error'] = str(error)
        report['stderr'] = getattr(error, 'stderr', None)
    finally:
        report['sources_unchanged'] = report['source_sha256'] == {
            str(p.relative_to(ROOT)): sha(p) for p in sources}
        if not report['sources_unchanged']:
            report['passed'] = False
            report['error'] = 'source changed during build/run'
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = run(args.qemu, args.out)
    print(json.dumps({k: v for k, v in result.items() if k != 'commands'}, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
