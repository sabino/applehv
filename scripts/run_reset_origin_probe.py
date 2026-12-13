#!/usr/bin/env python3
"""Single-step the unchanged EL2 reset qualifier with original synthetic inputs."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / 'platform/baremetal/reset-origin'
PRODUCTION = ROOT / 'platform/baremetal/pinephone-a64-a32-display-handoff/psci_reset_vector.S'
MAGIC = 0x41485652
ESR = 0x4a005253
STATE_WORDS = 14
MAX_STEPS = 128


def cases():
    """Explicit expected outcomes, independent of the production instructions."""
    result = []

    def add(name, *, esr=ESR, spsr=0x1d3, request=MAGIC, accepted=False):
        result.append(dict(name=name, esr=esr, spsr=spsr,
                           request=request, accepted=accepted))

    add('svc-arm', accepted=True)
    add('svc-thumb', spsr=0x1f3, accepted=True)
    add('svc-thumb-flags', spsr=0xf80f01f3, accepted=True)
    for bit in range(16, 25):
        add(f'svc-reserved-iss-bit-{bit}', esr=ESR | (1 << bit), accepted=True)
    add('svc-all-reserved-iss-arm', esr=ESR | 0x01ff0000, accepted=True)
    add('svc-all-reserved-iss-thumb', esr=ESR | 0x01ff0000,
        spsr=0x1f3, accepted=True)
    for name, mode in [('usr32', 0x10), ('fiq32', 0x11), ('irq32', 0x12),
                       ('mon32', 0x16), ('abt32', 0x17), ('hyp32', 0x1a),
                       ('und32', 0x1b), ('sys32', 0x1f),
                       ('a64-el0t', 0), ('a64-el1t', 4), ('a64-el1h', 5),
                       ('a64-el2h', 9)]:
        add(name, spsr=0x1c0 | mode)
    add('hvc64-ec', esr=0x5a005253)
    add('smc32-ec', esr=0x4e005253)
    add('svc32-ec', esr=0x46005253)
    add('unknown-ec', esr=0x02005253)
    add('wrong-il', esr=0x48005253)
    add('wrong-immediate', esr=0x4a005252)
    add('zero-immediate', esr=0x4a000000)
    add('zero-request', request=0)
    add('wrong-request-low-bit', request=MAGIC ^ 1)
    add('wrong-request-high-bit', request=MAGIC ^ 0x80000000)
    return result


def validate_witness(case, witness, symbols, smc_pc, store_pcs, handler_sha256):
    """Require captured input readbacks and instruction/sink evidence together."""
    try:
        trace = witness['pc_trace']
        state = witness['state_words']
        accepted = case['accepted']
        park = symbols['fixture_sink_park' if accepted else 'ahv_el2_reset_unexpected']
        if (witness.get('error') or not 1 <= len(trace) <= MAX_STEPS or
                len(state) != STATE_WORDS or trace[0] != symbols['_start'] or
                witness['stop_pc'] != park or trace[-1] != park or
                trace.count(park) != 1 or
                witness['handler_sha256_before'] != handler_sha256 or
                witness['handler_sha256_after'] != handler_sha256 or
                any(pc in trace for pc in store_pcs) or
                symbols['fixture_failure_park'] in trace or
                state[0] != 12 or state[13] != 8 or
                state[1:4] != [case['esr'], case['spsr'], case['request']] or
                state[9:12] != [0, 0, 0]):
            return False
        for name in ('fixture_el2', 'ahv_el2_a32_reset'):
            if trace.count(symbols[name]) != 1:
                return False
        if not trace.index(symbols['fixture_el2']) < trace.index(symbols['ahv_el2_a32_reset']):
            return False
        if accepted:
            sink_vector = symbols['fixture_el3_vectors'] + 0x400
            return (trace.count(smc_pc) == 1 and trace.count(sink_vector) == 1 and
                    symbols['ahv_el2_reset_unexpected'] not in trace and
                    trace.index(symbols['ahv_el2_a32_reset']) < trace.index(smc_pc) <
                    trace.index(sink_vector) < len(trace) - 1 and
                    state[4:8] == [1, 0x84000009, 0x5e000000, smc_pc + 4] and
                    state[8] & 0x1f == 9 and state[12] == 12 and
                    witness['final_cpsr'] & 0xf == 0xd)
        return (smc_pc not in trace and symbols['fixture_sink_park'] not in trace and
                symbols['fixture_el3_vectors'] + 0x400 not in trace and
                state[4:9] == [0] * 5 and state[12] == 0 and
                witness['final_cpsr'] & 0xf == 9)
    except (KeyError, TypeError, ValueError, IndexError):
        return False


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def debugger_script(elf, endpoint, case, symbols, store_pcs, handler_bytes, witness_path):
    """The debugger writes only the fixture's 24-byte input area before entry."""
    return f'''import gdb, hashlib, json, struct
gdb.execute('set pagination off')
gdb.execute('set confirm off')
gdb.execute('set remotetimeout 2')
gdb.execute('file ' + {str(elf)!r})
gdb.execute('target remote ' + {str(endpoint)!r})
trace = []
result = {{}}
try:
    inferior = gdb.selected_inferior()
    inferior.write_memory({symbols['fixture_case']}, struct.pack('<QQQ',
        {case['esr']}, {case['spsr']}, {case['request']}))
    def handler_digest():
        return hashlib.sha256(bytes(inferior.read_memory(
            {symbols['ahv_el2_a32_reset']}, {handler_bytes}))).hexdigest()
    result['handler_sha256_before'] = handler_digest()
    parks = {{{symbols['fixture_sink_park']}, {symbols['fixture_failure_park']},
              {symbols['ahv_el2_reset_unexpected']}}}
    stores = {set(store_pcs)!r}
    for _ in range({MAX_STEPS}):
        pc = int(gdb.parse_and_eval('$pc'))
        trace.append(pc)
        if pc in parks or pc in stores:
            break
        gdb.execute('stepi', to_string=True)
    result['pc_trace'] = trace
    result['stop_pc'] = int(gdb.parse_and_eval('$pc'))
    result['final_cpsr'] = int(gdb.parse_and_eval('$cpsr'))
    result['handler_sha256_after'] = handler_digest()
    result['state_words'] = list(struct.unpack('<14Q', bytes(inferior.read_memory(
        {symbols['fixture_state']}, {STATE_WORDS * 8}))))
except Exception as error:
    result['error'] = str(error)
    result['pc_trace'] = trace
finally:
    with open({str(witness_path)!r}, 'w') as stream:
        json.dump(result, stream, indent=2)
        stream.write('\\n')
    gdb.execute('disconnect', to_string=True)
'''


def run(output):
    output = Path(output).resolve()
    if output.exists() or not output.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('output must be a new directory under work/')
    output.mkdir(parents=True)
    tools = {name: shutil.which(name) for name in
             ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump', 'llvm-nm',
              'qemu-system-aarch64', 'gdb')}
    sources = [PRODUCTION, FIXTURE / 'probe.S', FIXTURE / 'link.ld', FIXTURE / 'README.md',
               ROOT / 'tests/test_reset_origin_probe.py', Path(__file__).resolve()]
    report = dict(schema_version=1, passed=False,
                  environment='QEMU virt-11.1 Cortex-A53 TCG; one CPU; secure EL3 and EL2',
                  apple_code_executed=False, disk_attached=False, physical_execution=False,
                  synthetic_exception_register_inputs=True, real_a32_hvc_routing_tested=False,
                  watchdog_model_added=False, sink_returns_to_watchdog=False,
                  source_sha256={str(p.relative_to(ROOT)): digest(p) for p in sources},
                  commands=[], cases=[])

    def command(argv):
        argv = list(map(str, argv))
        report['commands'].append(argv)
        return subprocess.run(argv, cwd=output, check=True, capture_output=True,
                              text=True, timeout=20).stdout

    try:
        if not all(tools.values()):
            raise RuntimeError('Clang/LLD, LLVM tools, QEMU and AArch64-capable GDB are required')
        report['qemu_version'] = command([tools['qemu-system-aarch64'], '--version']).splitlines()[0]
        for source, name in [(FIXTURE / 'probe.S', 'probe'), (PRODUCTION, 'reset')]:
            command([tools['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                     '-c', source, '-o', output / (name + '.o')])
        elf = output / 'probe.elf'
        command([tools['ld.lld'], '-T', FIXTURE / 'link.ld', '-o', elf,
                 output / 'probe.o', output / 'reset.o'])
        if command([tools['llvm-nm'], '-u', elf]).strip():
            raise RuntimeError('Unresolved fixture or production symbols')
        symbols_text = command([tools['llvm-nm'], '-an', elf])
        (output / 'symbols.txt').write_text(symbols_text)
        symbols = {name: int(address, 16) for address, _, name in
                   re.findall(r'^([0-9a-f]+) (\w) (\S+)$', symbols_text, re.M)}
        disassembly = command([tools['llvm-objdump'], '-d', '--no-show-raw-insn', elf])
        (output / 'disassembly.txt').write_text(disassembly)
        production_disassembly = command([tools['llvm-objdump'], '-d', '--no-show-raw-insn',
                                          '--section=.reset', elf])
        instructions = [(int(address, 16), mnemonic) for address, mnemonic in
                        re.findall(r'^\s*([0-9a-f]+):\s+(\w+)', production_disassembly, re.M)]
        smcs = [address for address, mnemonic in instructions if mnemonic == 'smc']
        stores = [address for address, mnemonic in instructions if mnemonic in ('str', 'stp')]
        if len(smcs) != 1 or len(stores) != 3:
            raise RuntimeError('Expected exactly one production SMC and three watchdog stores')
        command([tools['llvm-objcopy'], '--only-section=.reset', '-O', 'binary',
                 elf, output / 'production-handler.bin'])
        handler = (output / 'production-handler.bin').read_bytes()
        if len(handler) > 112:
            raise RuntimeError('Production handler exceeds the unchanged vector slot')
        report.update(handler_bytes=len(handler), handler_sha256=digest(output / 'production-handler.bin'),
                      elf_sha256=digest(elf), symbols=symbols, smc_pc=smcs[0], watchdog_store_pcs=stores)
        for case in cases():
            out = output / case['name']; out.mkdir()
            with tempfile.TemporaryDirectory(prefix='ahv-reset-origin-') as temporary:
                endpoint = Path(temporary) / 'gdb'
                argv = [tools['qemu-system-aarch64'], '-M',
                        'virt-11.1,virtualization=on,secure=on', '-cpu', 'cortex-a53',
                        '-accel', 'tcg', '-smp', '1', '-m', '128M', '-display', 'none',
                        '-serial', 'none', '-monitor', 'none', '-nic', 'none', '-no-reboot',
                        '-S', '-gdb', f'unix:{endpoint},server=on,wait=off',
                        '-device', f'loader,file={elf},cpu-num=0']
                (out / 'command.json').write_text(json.dumps(argv, indent=2) + '\n')
                witness_path = out / 'witness.json'
                script = out / 'inspect.py'
                script.write_text(debugger_script(elf, endpoint, case, symbols, stores,
                                                  len(handler), witness_path))
                with (out / 'qemu-stderr.txt').open('w') as stderr:
                    process = subprocess.Popen(argv, stdout=subprocess.DEVNULL, stderr=stderr)
                    try:
                        deadline = time.monotonic() + 3
                        while not endpoint.exists():
                            if process.poll() is not None or time.monotonic() >= deadline:
                                raise RuntimeError('QEMU did not expose its local debugger socket')
                            time.sleep(0.01)
                        debug_argv = [tools['gdb'], '-nx', '-nh', '-batch', '-q',
                                      '-iex', 'set auto-load off', '-x', str(script)]
                        (out / 'gdb-command.json').write_text(json.dumps(debug_argv, indent=2) + '\n')
                        debug = subprocess.run(debug_argv, check=False,
                                               capture_output=True, text=True, timeout=10)
                        (out / 'gdb-stdout.txt').write_text(debug.stdout)
                        (out / 'gdb-stderr.txt').write_text(debug.stderr)
                        debug.check_returncode()
                        witness = json.loads(witness_path.read_text())
                    finally:
                        process.terminate()
                        try:
                            process.wait(timeout=2)
                        except subprocess.TimeoutExpired:
                            process.kill(); process.wait(timeout=2)
            passed = validate_witness(case, witness, symbols, smcs[0], stores,
                                      report['handler_sha256'])
            report['cases'].append(dict(case, passed=passed, witness_sha256=digest(witness_path),
                                        instruction_steps=len(witness['pc_trace']),
                                        stop_pc=witness.get('stop_pc'),
                                        qemu_exit_code=process.returncode))
            print(f"{case['name']}: {'PASS' if passed else 'FAIL'}", flush=True)
        report['sources_stable'] = all(digest(ROOT / name) == value
                                       for name, value in report['source_sha256'].items())
        report['passed'] = (report['sources_stable'] and len(report['cases']) == len(cases()) and
                            all(case['passed'] for case in report['cases']))
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        report['error'] = str(error)
        stderr = getattr(error, 'stderr', None)
        report['tool_stderr'] = stderr.decode(errors='replace') if isinstance(stderr, bytes) else stderr
    finally:
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    result = run(args.out)
    print(json.dumps({'passed': result['passed'], 'cases': len(result['cases']),
                      'report': str(args.out / 'report.json'),
                      'error': result.get('error')}, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
