#!/usr/bin/env python3
"""Execute the physical handoff monitor/sentinel in a CPU/RAM QEMU harness.

No Apple software, physical device, display controller or storage is used.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import socket
import struct
import subprocess
import tempfile
import time

if __package__:
    from scripts.build_pinephone_a32_display_handoff import build
    from scripts.check_pinephone_framebuffer import synthetic_fdt
    from scripts.decode_pinephone_sram_boot_log import decode
else:
    from build_pinephone_a32_display_handoff import build
    from check_pinephone_framebuffer import synthetic_fdt
    from decode_pinephone_sram_boot_log import decode

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/pinephone-a64-a32-display-handoff'
FB = 0x47c00000
FB_SIZE = 720 * 1440 * 4
JOURNAL_SEED = struct.pack('<8I', 0x31564841, 1, 508, 0, 0, 0, 0, 32) + bytes(4064)
VALID_EVENTS = [(1, 80), (3, 0x1d3), (1, 81), (3, 0),
                (1, 82), (3, 1), (1, 83), (3, 2)]


def validate_result(raw, pixels, registers, case):
    """Validate the observed CPU mode, complete journal, and actual RAM pixels."""
    if case not in ('valid', 'bad-hvc', 'bad-descriptor', 'bad-framebuffer') or len(raw) != 4096 or len(pixels) != FB_SIZE:
        return False
    try:
        journal = decode(raw, journal_address=0x12000)
    except ValueError:
        return False
    if case != 'valid':
        return (raw == JOURNAL_SEED and not any(pixels) and
                re.search(r'\bPSTATE=[0-9a-fA-F]{8}\b[^\r\n]*\bEL2h\b',
                          registers) is not None and
                re.search(r'\bPC=[0-9a-fA-F]{16}\b', registers) is not None)
    if (journal['header']['next_seq'] != len(VALID_EVENTS) or
            journal['header']['latest_stage'] != 83 or
            journal['missing_slots'] or journal['partial_slots'] or
            [(event['kind'], event['payload']) for event in journal['events']] != VALID_EVENTS):
        return False
    psr = re.search(r'\bPSR=([0-9a-fA-F]{8})\b[^\r\n]*\bsvc32\b', registers)
    pc = re.search(r'\bR15=([0-9a-fA-F]{8})\b', registers)
    sp = re.search(r'\bR13=([0-9a-fA-F]{8})\b', registers)
    if not psr or not pc or not sp:
        return False
    if ((int(psr.group(1), 16) & 0x1ff) != 0x1d3 or not (
            0x43000000 <= int(pc.group(1), 16) < 0x43010000) or
            int(sp.group(1), 16) != 0x43100000):
        return False
    def pixel(x, y):
        offset = (y * 720 + x) * 4
        return pixels[offset:offset + 4]
    background = b'\x24\x14\x09\xff'
    foreground = b'\xfa\xf4\xe8\xff'
    return (pixel(0, 0) == background and
            pixel(28, 0) == foreground and
            pixel(28, 32) == background and
            pixel(24, 128) == foreground and
            pixel(24, 160) == background and
            pixel(24, 192) == foreground)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def descriptor(valid=True):
    return struct.pack('<16I', 0x42464841, 1 if valid else 2, 64, 3,
                       FB, FB_SIZE, 720, 1440, 2880, 1, 0x12000, 4096,
                       0x43000000, 0x10000, 0x430f0000, 0x10000)


def build_wrapper(out, bad_hvc=False):
    objects = []
    for name in ('qemu-start.S', 'monitor.S'):
        obj = out / (name + '.o')
        subprocess.run(['clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                        *(['-DBAD_HVC'] if bad_hvc else []), '-c',
                        str(SOURCE / name), '-o', str(obj)], check=True,
                       capture_output=True)
        objects.append(str(obj))
    elf = out / 'harness.elf'
    subprocess.run(['ld.lld', '-T', str(SOURCE / 'qemu-link.ld'), '-o',
                    str(elf), *objects], check=True, capture_output=True)
    subprocess.run(['llvm-objcopy', '-O', 'binary', str(elf),
                    str(out / 'Image')], check=True, capture_output=True)


def execute(qemu, out, payload, case):
    out.mkdir()
    build_wrapper(out, bad_hvc=case == 'bad-hvc')
    record = bytearray(descriptor(case != 'bad-descriptor'))
    if case == 'bad-framebuffer':
        struct.pack_into('<I', record, 16, 0x42000000)
    (out / 'descriptor.bin').write_bytes(record)
    (out / 'journal-seed.bin').write_bytes(JOURNAL_SEED)
    fdt = synthetic_fdt(out, 128)
    with tempfile.TemporaryDirectory(prefix='ahv-handoff-') as temp:
        qmp_path = Path(temp) / 'qmp'
        argv = [str(qemu), '-M', 'applehv-pinephone-contract,virtualization=on,'
                'secure=off,gic-version=2', '-cpu', 'cortex-a53', '-accel', 'tcg',
                '-smp', '1', '-m', '128M', '-display', 'none', '-serial', 'null',
                '-serial', 'null', '-monitor', 'none', '-nic', 'none',
                '-no-reboot', '-kernel', str(out / 'Image'), '-dtb', str(fdt),
                '-qmp', f'unix:{qmp_path},server=on,wait=off']
        for path, address in [(payload, 0x43000000),
                              (out / 'descriptor.bin', 0x43200000),
                              (out / 'journal-seed.bin', 0x12000)]:
            argv += ['-device', f'loader,file={path},addr={address:#x},force-raw=on']
        (out / 'command.json').write_text(json.dumps(argv, indent=2) + '\n')
        with (out / 'stderr.txt').open('wb') as err:
            proc = subprocess.Popen(argv, stdout=subprocess.DEVNULL, stderr=err)
            try:
                deadline = time.monotonic() + 10
                while not qmp_path.exists():
                    if proc.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError('QEMU startup failed: ' +
                                           (out / 'stderr.txt').read_text())
                    time.sleep(.02)
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.settimeout(3)
                    sock.connect(str(qmp_path))
                    stream = sock.makefile('rb')
                    json.loads(stream.readline())

                    def qmp(name, args=None):
                        req = {'execute': name}
                        if args is not None:
                            req['arguments'] = args
                        sock.sendall((json.dumps(req) + '\n').encode())
                        while True:
                            response = json.loads(stream.readline())
                            if 'error' in response:
                                raise RuntimeError(str(response))
                            if 'return' in response:
                                return response['return']

                    qmp('qmp_capabilities')
                    while time.monotonic() < deadline:
                        qmp('pmemsave', {'val': 0x12000, 'size': 4096,
                                        'filename': str(out / 'journal.bin')})
                        raw = (out / 'journal.bin').read_bytes()
                        if struct.unpack_from('<I', raw, 20)[0] in (83, 84):
                            break
                        if case != 'valid' and time.monotonic() > deadline - 8:
                            break
                        time.sleep(.05)
                    qmp('stop')
                    qmp('pmemsave', {'val': FB, 'size': FB_SIZE,
                                    'filename': str(out / 'framebuffer.bin')})
                    registers = qmp('human-monitor-command',
                                    {'command-line': 'info registers'})
                    (out / 'registers.txt').write_text(registers)
                    qmp('quit')
                    proc.wait(timeout=5)
                    stream.close()
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
    journal = decode(raw, journal_address=0x12000)
    (out / 'journal.json').write_text(json.dumps(journal, indent=2) + '\n')
    stage = struct.unpack_from('<I', raw, 20)[0]
    pixels = (out / 'framebuffer.bin').read_bytes()
    passed = validate_result(raw, pixels, registers, case)
    if case == 'valid':
        rgb = bytearray()
        for i in range(0, len(pixels), 4):
            rgb.extend((pixels[i + 2], pixels[i + 1], pixels[i]))
        (out / 'framebuffer.ppm').write_bytes(b'P6\n720 1440\n255\n' + rgb)
    return {'case': case, 'passed': passed, 'latest_stage': stage,
            'image_sha256': sha(out / 'Image'),
            'framebuffer_sha256': sha(out / 'framebuffer.bin')}


def run(qemu, out):
    out.mkdir(parents=True, exist_ok=False)
    built = build(out / 'payload')
    report = {'passed': False, 'physical_executed': False,
              'panel_or_cache_transition_validated': False,
              'qemu_sha256': sha(qemu), 'payload': built,
              'monitor_sha256': sha(SOURCE / 'monitor.S'), 'cases': []}
    try:
        for case in ('valid', 'bad-hvc', 'bad-descriptor', 'bad-framebuffer'):
            report['cases'].append(execute(qemu, out / case,
                                          out / 'payload/a32-display-handoff.bin', case))
        report['passed'] = all(c['passed'] for c in report['cases'])
        if not report['passed']:
            raise RuntimeError('Handoff case failed; inspect retained evidence')
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(run(args.qemu.resolve(strict=True), args.out.resolve()), indent=2))
