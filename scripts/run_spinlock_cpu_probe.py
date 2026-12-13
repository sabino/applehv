#!/usr/bin/env python3
"""Execute the original ARM spinlock helper at EL0 in QEMU TCG only.

Fresh output, no firmware, block device, network or physical phone access.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/spinlock-cpu'
HELPER = ROOT / 'platform/native/pinephone-xnu-compat/spinlock_atomic.S'
PASS_LINES = ('FAST_ACQUIRE_PASS', 'CALLEE_REGISTERS_PASS',
              'CONTENDED_EXCHANGE_PASS', 'CLEARED_EXCLUSIVE_FAILS_PASS',
              'UNMAPPED_FAULT_PASS', 'READONLY_FAULT_PASS',
              'SPINLOCK_CPU_A32_USER_PASS',
              'QEMU_TCG_ONLY_NO_APPLE_NO_PHYSICAL_EXECUTION')


def validate_output(raw, negative=False):
    lines = raw.splitlines()
    if negative:
        return lines == ['SPINLOCK_CPU_FAIL']
    return tuple(lines) == PASS_LINES


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=False)
    programs = {n: shutil.which(n) for n in
                ('clang', 'ld.lld', 'llvm-objcopy', 'qemu-system-aarch64')}
    sources = [*sorted(SOURCE.iterdir()), HELPER, Path(__file__).resolve()]
    report = {'schema_version': 1, 'passed': False, 'apple_code_executed': False,
              'physical_pinephone_executed': False, 'stage2_enabled': False,
              'environment': 'QEMU virt-11.1 Cortex-A53 TCG, one CPU',
              'source_sha256': {str(p.relative_to(ROOT)): digest(p) for p in sources},
              'commands': [], 'runs': {}}

    def command(*args, cwd):
        argv = list(map(str, args)); report['commands'].append(argv)
        return subprocess.run(argv, cwd=cwd, check=True, capture_output=True, text=True).stdout

    try:
        if not all(programs.values()):
            raise RuntimeError('Clang/LLD, llvm-objcopy and QEMU are required')
        for name, negative in [('normal', False), ('unexpected-undefined', True)]:
            out = output / name; out.mkdir()
            command(programs['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                    '-marm', f'-DNEGATIVE_CONTROL={int(negative)}', '-c',
                    SOURCE / 'a32.S', '-o', out / 'a32.o', cwd=out)
            command(programs['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                    '-marm', '-c', HELPER, '-o', out / 'atomic.o', cwd=out)
            command(programs['ld.lld'], '-T', SOURCE / 'a32.ld', '-o', out / 'a32.elf',
                    out / 'a32.o', out / 'atomic.o', cwd=out)
            command(programs['llvm-objcopy'], '-O', 'binary', out / 'a32.elf',
                    out / 'a32.bin', cwd=out)
            (out / 'blob.S').write_text('.section .a32_blob, "a"\n.incbin "a32.bin"\n')
            for stem, src in [('entry', SOURCE / 'entry.S'), ('blob', out / 'blob.S')]:
                command(programs['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                        '-c', src, '-o', out / (stem + '.o'), cwd=out)
            elf = out / 'probe.elf'
            command(programs['ld.lld'], '-T', SOURCE / 'link.ld', '-o', elf,
                    out / 'entry.o', out / 'blob.o', cwd=out)
            argv = [programs['qemu-system-aarch64'], '-M',
                    'virt-11.1,virtualization=on,secure=off', '-cpu', 'cortex-a53',
                    '-accel', 'tcg', '-smp', '1', '-m', '128M', '-display', 'none',
                    '-serial', 'stdio', '-monitor', 'none', '-nic', 'none',
                    '-no-reboot', '-kernel', str(elf)]
            report['commands'].append(argv)
            with subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  text=True) as process:
                try:
                    stdout, stderr = process.communicate(timeout=3)
                except subprocess.TimeoutExpired:
                    process.terminate()
                    try:
                        stdout, stderr = process.communicate(timeout=3)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        stdout, stderr = process.communicate()
            (out / 'serial.txt').write_text(stdout)
            (out / 'stderr.txt').write_text(stderr)
            report['runs'][name] = {'passed': validate_output(stdout, negative),
                                    'negative_control': negative,
                                    'exit_code': process.returncode,
                                    'elf_sha256': digest(elf)}
            print(name + ':\n' + stdout, end='', flush=True)
        report['sources_stable'] = all(digest(ROOT / n) == h for n, h in report['source_sha256'].items())
        report['passed'] = report['sources_stable'] and all(r['passed'] for r in report['runs'].values())
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    result = run(parser.parse_args().out)
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
