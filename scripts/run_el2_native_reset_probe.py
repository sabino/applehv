#!/usr/bin/env python3
"""Execute the reset qualifier and MMIO operation against an original RAM sink.

Exception register inputs are synthetic. This does not claim real A32 HVC
routing, a physical watchdog, or firmware execution.
"""
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
from scripts.run_reset_origin_probe import cases, FIXTURE, ROOT, ESR, MAGIC

SOURCE = ROOT / 'platform/baremetal/pinephone-a64-a32-display-handoff/native_reset_vector.S'
SINK = 0x40208000


def run(output):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    names = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'qemu-system-aarch64', 'gdb')
    tools = {n: shutil.which(n) for n in names}
    if not all(tools.values()):
        raise RuntimeError('Clang, LLVM, QEMU and AArch64-capable GDB are required')
    def command(argv):
        result = subprocess.run(list(map(str, argv)), text=True, capture_output=True, timeout=20)
        if result.returncode:
            raise RuntimeError(result.stdout + result.stderr)
        return result.stdout
    command([tools['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
             '-c', FIXTURE / 'probe.S', '-o', output / 'fixture.o'])
    command([tools['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
             '-DAHV_EL2_RESET_TIMER_BASE=0x40208000', '-c', SOURCE, '-o', output / 'reset.o'])
    command([tools['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
             '-c', SOURCE, '-o', output / 'production.o'])
    link = (FIXTURE / 'link.ld').read_text().replace('<= 112', '<= 256')
    (output / 'link.ld').write_text(link)
    elf = output / 'probe.elf'
    command([tools['ld.lld'], '-T', output / 'link.ld', '-o', elf,
             output / 'fixture.o', output / 'reset.o'])
    assert not command([tools['llvm-nm'], '-u', elf]).strip()
    symbols = {name: int(at,16) for at, _, name in re.findall(
        r'^([0-9a-f]+) (\w) (\S+)$', command([tools['llvm-nm'], '-an', elf]), re.M)}
    disassembly = command([tools['llvm-objdump'], '-d', '--no-show-raw-insn', output / 'production.o'])
    assert not re.search(r'\bsmc\b', disassembly)
    (output / 'production-disassembly.txt').write_text(disassembly)
    trials = [dict(c, cfg=0xa5a50001, mode=0x5a5a022f) for c in cases()]
    for name,cfg,mode in [('disabled',0xa5a50001,0x5a5a022e),
                          ('wrong-timeout',0xa5a50001,0x5a5a021f),
                          ('interrupt-only',0xa5a50002,0x5a5a022f),
                          ('no-reset',0xa5a50000,0x5a5a022f)]:
        trials.append(dict(name=name,esr=ESR,spsr=0x13,request=MAGIC,
                           accepted=False,cfg=cfg,mode=mode))
    report = dict(passed=False, physical_execution=False, real_a32_hvc_routing_tested=False,
                  synthetic_exception_register_inputs=True, ram_mmio_sink=True,
                  firmware_called=False, source_sha256=hashlib.sha256(SOURCE.read_bytes()).hexdigest(), cases=[])
    for case in trials:
        out = output / case['name']; out.mkdir()
        with tempfile.TemporaryDirectory(prefix='ahv-el2-direct-') as temporary:
            endpoint = Path(temporary) / 'gdb'
            argv = [tools['qemu-system-aarch64'], '-M','virt,virtualization=on,secure=on',
                    '-cpu','cortex-a53','-smp','1','-m','128M','-display','none','-serial','none',
                    '-monitor','none','-nic','none','-S','-gdb',f'unix:{endpoint},server=on,wait=off',
                    '-device',f'loader,file={elf.resolve()},cpu-num=0']
            witness = out / 'witness.json'
            script = out / 'inspect.py'
            script.write_text(f'''import gdb,json,struct
gdb.execute('set pagination off')
gdb.execute('set confirm off')
gdb.execute('file '+{str(elf.resolve())!r})
gdb.execute('target remote '+{str(endpoint)!r})
i=gdb.selected_inferior()
i.write_memory({symbols['fixture_case']},struct.pack('<QQQ',{case['esr']},{case['spsr']},{case['request']}))
i.write_memory({SINK},bytes([0xcc])*256)
i.write_memory({SINK+0xb4},struct.pack('<II',{case['cfg']},{case['mode']}))
trace=[]
parks={{{symbols['ahv_el2_reset_unexpected']},{symbols['fixture_failure_park']},{symbols['fixture_sink_park']}}}
for _ in range(128):
 p=int(gdb.parse_and_eval('$pc'));trace.append(p)
 if p in parks:break
 gdb.execute('stepi',to_string=True)
result=dict(trace=trace,stop_pc=int(gdb.parse_and_eval('$pc')),
            sink_hex=bytes(i.read_memory({SINK},256)).hex(),
            state=list(struct.unpack('<14Q',bytes(i.read_memory({symbols['fixture_state']},112)))))
with open({str(witness.resolve())!r},'w') as f:json.dump(result,f)
gdb.execute('disconnect',to_string=True)
''')
            with (out / 'qemu-stderr.txt').open('w') as log:
                process = subprocess.Popen(argv, stdout=subprocess.DEVNULL, stderr=log)
                try:
                    deadline = time.monotonic()+3
                    while not endpoint.exists():
                        if process.poll() is not None or time.monotonic()>deadline:
                            raise RuntimeError('QEMU debugger did not appear')
                        time.sleep(.01)
                    command([tools['gdb'],'-nx','-nh','-batch','-q','-iex','set auto-load off','-x',script])
                finally:
                    process.terminate(); process.wait(timeout=3)
            actual = json.loads(witness.read_text())
            expected = bytearray([0xcc])*256
            expected[0xb4:0xb8] = case['cfg'].to_bytes(4,'little')
            expected[0xb8:0xbc] = case['mode'].to_bytes(4,'little')
            if case['accepted']:
                expected[0xb8:0xbc] = ((case['mode'] & ~0xf1)|0x11).to_bytes(4,'little')
                expected[0xb0:0xb4] = (0x14af).to_bytes(4,'little')
            passed = (actual['stop_pc']==symbols['ahv_el2_reset_unexpected'] and
                      actual['sink_hex']==expected.hex() and
                      actual['state'][4:13]==[0]*9 and actual['state'][13]==8)
            report['cases'].append(dict(name=case['name'],accepted=case['accepted'],passed=passed))
            if not passed: raise RuntimeError('EL2 direct-reset fixture failed: '+case['name'])
    report['passed'] = all(c['passed'] for c in report['cases'])
    (output / 'report.json').write_text(json.dumps(report,indent=2)+'\n')
    return report


if __name__ == '__main__':
    import argparse
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True)
    print(json.dumps(run(p.parse_args().out),indent=2))
