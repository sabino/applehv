#!/usr/bin/env python3
"""Run the original timer probe at nonsecure EL1 after a secure EL3 reset.

No physical hardware or Apple software is accessed. The missing-group control
must time out, proving the success does not rely on security-disabled GIC.
"""
import argparse
import json
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time

if __package__:
    from scripts.build_pinephone_a32_display_handoff import build
    from scripts.run_pinephone_a32_display_handoff import descriptor, JOURNAL_SEED, sha
    from scripts.decode_pinephone_sram_boot_log import decode
    from scripts.check_pinephone_framebuffer import synthetic_fdt
else:
    from build_pinephone_a32_display_handoff import build
    from run_pinephone_a32_display_handoff import descriptor, JOURNAL_SEED, sha
    from decode_pinephone_sram_boot_log import decode
    from check_pinephone_framebuffer import synthetic_fdt

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/pinephone-a32-ns-timer'
MONITOR = ROOT / 'platform/baremetal/pinephone-a64-a32-display-handoff'


def validate_journal(raw, missing_group=False, *, physical_prefix=False,
                     expected_hz=None):
    log = decode(raw, journal_address=0x12000)
    if log['missing_slots'] or log['partial_slots']:
        return False
    events = log['events']
    if physical_prefix:
        starts = [index for index, event in enumerate(events)
                  if event['kind'] == 1 and event['payload'] == 90]
        if len(starts) != 1:
            return False
        events = events[starts[0]:]
    groups = []
    for event in events:
        if event['kind'] == 1:
            groups.append((event['payload'], []))
        elif event['kind'] == 3 and groups:
            groups[-1][1].append(event['payload'])
        else:
            return False
    expected = ([90, 91, 92, 97, 95] if missing_group else
                [90, 91, 92, 93, 93, 93, 97, 94])
    if [stage for stage, values in groups] != expected:
        return False
    words = []
    for stage, values in groups:
        if len(values) % 2 or any(value > 0xffff for value in values):
            return False
        words.append([values[i] | values[i+1] << 16 for i in range(0, len(values), 2)])
    entry, before, configured = words[:3]
    final = words[-2]
    if len(entry) != 5 or len(before) != 5 or len(configured) != 5 or len(final) != 6:
        return False
    cpsr, sctlr, freq, ctlp, ctlv = entry
    if expected_hz is not None and freq != expected_hz:
        return False
    if (cpsr & 0x1ff) != 0x1d3 or sctlr & 5 or ctlp != 2 or ctlv != 2:
        return False
    if not 4 <= freq <= 1000000000 or not before[0] & 0x400:
        return False
    count, unexpected, low, high, ctlp, ctlv = final
    elapsed = low | high << 32
    if unexpected or ctlp != 2 or ctlv != 2:
        return False
    if missing_group:
        return count == 0 and elapsed >= freq * 2
    if (not configured[0] & 1 or not configured[1] & 1 or
            not configured[2] & (1 << 30) or configured[3] < 0x80):
        return False
    return (words[3:6] == [[30, 1], [30, 2], [30, 3]] and count == 3 and
            freq // 2 <= elapsed < freq * 2)



def execute(qemu, out, payload, missing_group, cntfrq=None):
    out.mkdir()
    objects = []
    for source in (SOURCE / 'qemu-start.S', MONITOR / 'monitor.S'):
        obj = out / (source.stem + '.o')
        subprocess.run(['clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                        *(['-DOMIT_TIMER_GROUP'] if missing_group else []),
                        '-c', str(source), '-o', str(obj)], check=True,
                       capture_output=True)
        objects.append(str(obj))
    subprocess.run(['ld.lld', '-T', str(MONITOR / 'qemu-link.ld'), '-o',
                    str(out / 'harness.elf'), *objects], check=True, capture_output=True)
    subprocess.run(['llvm-objcopy', '-O', 'binary', str(out / 'harness.elf'),
                    str(out / 'harness.bin')], check=True, capture_output=True)
    # Reset EL3 flash trampoline: ldr x0, +8; br x0; .quad 0x40080000.
    (out / 'reset.bin').write_bytes(struct.pack('<IIQ', 0x58000040, 0xd61f0000, 0x40080000))
    (out / 'descriptor.bin').write_bytes(descriptor())
    (out / 'seed.bin').write_bytes(JOURNAL_SEED)
    fdt = synthetic_fdt(out, 128)
    with tempfile.TemporaryDirectory(prefix='ahv-ns-timer-') as temp:
        sockpath = Path(temp) / 'qmp'
        cmd = [str(qemu), '-M', 'applehv-pinephone-contract,virtualization=on,secure=on,gic-version=2',
               '-cpu', 'cortex-a53' + (f',cntfrq={cntfrq}' if cntfrq else ''),
               '-accel', 'tcg', '-smp', '1', '-m', '128M',
               '-display', 'none', '-serial', 'null', '-serial', 'null', '-serial', 'null',
               '-monitor', 'none', '-nic', 'none', '-no-reboot', '-bios', str(out / 'reset.bin'),
               '-dtb', str(fdt), '-qmp', f'unix:{sockpath},server=on,wait=off']
        for path, address in ((out / 'harness.bin', 0x40080000), (payload, 0x43000000),
                              (out / 'descriptor.bin', 0x43200000), (out / 'seed.bin', 0x12000)):
            cmd += ['-device', f'loader,file={path},addr={address:#x},force-raw=on']
        (out / 'command.json').write_text(json.dumps(cmd, indent=2)+'\n')
        with (out / 'stderr.txt').open('wb') as err:
            proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=err)
            try:
                deadline = time.monotonic() + 8
                while not sockpath.exists():
                    if proc.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError('QEMU failed: '+(out/'stderr.txt').read_text())
                    time.sleep(.02)
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.settimeout(3); sock.connect(str(sockpath))
                    stream = sock.makefile('rb'); json.loads(stream.readline())
                    def qmp(command, args=None):
                        req={'execute':command}
                        if args is not None: req['arguments']=args
                        sock.sendall((json.dumps(req)+'\n').encode())
                        while True:
                            response=json.loads(stream.readline())
                            if 'error' in response: raise RuntimeError(str(response))
                            if 'return' in response: return response['return']
                    qmp('qmp_capabilities')
                    while time.monotonic() < deadline:
                        qmp('pmemsave', {'val':0x12000, 'size':4096, 'filename':str(out/'journal.bin')})
                        raw=(out/'journal.bin').read_bytes()
                        if struct.unpack_from('<I',raw,20)[0] in (94,95): break
                        time.sleep(.05)
                    qmp('stop')
                    registers=qmp('human-monitor-command',{'command-line':'info registers'})
                    (out/'registers.txt').write_text(registers)
                    qmp('pmemsave', {'val':0x47c00000,'size':0x3f5000,'filename':str(out/'framebuffer.bin')})
                    qmp('quit');proc.wait(timeout=5);stream.close()
            finally:
                if proc.poll() is None: proc.kill();proc.wait()
    decoded=decode(raw,journal_address=0x12000)
    (out/'decoded.json').write_text(json.dumps(decoded,indent=2)+'\n')
    expected_hz = 24000000 if cntfrq is None else cntfrq
    return {'passed':validate_journal(raw,missing_group,expected_hz=expected_hz),
            'expected_frequency_hz':expected_hz, 'missing_group':missing_group,
            'latest_stage':decoded['header']['latest_stage'],'qemu_exit':proc.returncode,
            'journal_sha256':sha(out/'journal.bin'),'framebuffer_sha256':sha(out/'framebuffer.bin')}


def run(qemu, out, cntfrq=None):
    out=out.resolve();out.mkdir(parents=True,exist_ok=False)
    payload=build(out/'payload',timer_probe=True)
    report={'physical_executed':False,'security_extensions_enabled':True,
            'qemu_sha256':sha(qemu),'payload':payload,'cases':[], 'passed':False}
    try:
        for missing in (False,True):
            report['cases'].append(execute(qemu.resolve(),out/('missing-group' if missing else 'valid'),
                                           out/'payload/a32-ns-timer.bin',missing,cntfrq))
        report['passed']=all(case['passed'] and case['qemu_exit']==0 for case in report['cases'])
    finally:
        (out/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    return report


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--cntfrq',type=int,choices=(24000000,62500000),
                        help='explicit CPU override; omitted tests the 24 MHz machine default')
    args=parser.parse_args()
    result=run(args.qemu,args.out,args.cntfrq)
    print(json.dumps(result,indent=2))
    raise SystemExit(0 if result['passed'] else 1)
