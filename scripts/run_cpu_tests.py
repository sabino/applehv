#!/usr/bin/env python3
"""Build/run original A32 tests in QEMU TCG, with fresh evidence and a fault control.

No Apple input, disk image, block device, firmware service or network is used.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/qemu-aarch32'
CHECKS = ('A32_SVC_ENTRY', 'THUMB_INTERWORK', 'UNDEFINED_RETURN',
          'SHORT_DESCRIPTOR_ALIAS', 'TRANSLATION_FAULT_RETURN', 'CONTROLLED_HVC_RETURN',
          'DEVICE_MAPPED_UART')
HELLO = 'Hello, world from AArch32! MMU on, Device-mapped UART.'


def validate_output(output, negative=False):
    """Reject incomplete, contradictory, duplicate or unexpected model results."""
    lines = output.splitlines()
    keys = [line.split('=', 1)[0] for line in lines if '=' in line]
    if len(keys) != len(set(keys)):
        return False
    if negative:
        return (lines.count('NEGATIVE_CONTROL_PASS') == 1 and
                'NEGATIVE_CONTROL_FAIL' not in lines and
                'CPU_TEST_PASS' not in lines and 'CPU_TEST_FAIL' not in lines and
                lines.count('UNEXPECTED_FAULT=0x0000000000000001') == 1 and
                lines.count('ESR_EL2=0x000000004a000054') == 1)
    required = [*(name + '=PASS' for name in CHECKS), HELLO, 'CPU_TEST_PASS',
                'LEGACY_PPMR=UNDEFINED', 'PPMR_RESULT=0x0000000000000001',
                'HCR_EL2=0x0000000000000000', 'UNEXPECTED_FAULT=0x0000000000000000',
                'QEMU_TCG_ONLY; NO_APPLE_CODE; NO_PINEPHONE_EXECUTION']
    return (all(lines.count(line) == 1 for line in required) and
            not any('FAIL' in line or line == 'LEGACY_PPMR=READ_COMPLETED' for line in lines))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(args, *, cwd, log):
    log.append([str(arg) for arg in args])
    return subprocess.run(args, cwd=cwd, check=True, capture_output=True, text=True).stdout


def build(out, tools, negative, commands):
    out.mkdir()
    common = ['-mcpu=cortex-a53', '-ffreestanding', '-fno-stack-protector',
              '-fno-pic', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(SOURCE)]
    run([tools['clang'], '--target=armv8a-none-eabi', '-marm', *common,
         '-c', SOURCE / 'a32.S', '-o', 'a32.o'], cwd=out, log=commands)
    run([tools['ld.lld'], '-T', SOURCE / 'a32.ld', '-o', 'a32.elf', 'a32.o'],
        cwd=out, log=commands)
    run([tools['llvm-objcopy'], '-O', 'binary', 'a32.elf', 'a32.bin'], cwd=out, log=commands)
    # Generated glue contains only our original supervisor test, at its linked VA.
    (out / 'blob.S').write_text('.section .a32_blob, "a"\n.incbin "a32.bin"\n')
    for name, source in [('start', SOURCE / 'start.S'), ('boot', SOURCE / 'boot.c'),
                         ('blob', out / 'blob.S')]:
        run([tools['clang'], '--target=aarch64-none-elf', *common, '-mgeneral-regs-only',
             f'-DNEGATIVE_CONTROL={int(negative)}', '-c', source, '-o', name + '.o'],
            cwd=out, log=commands)
    run([tools['ld.lld'], '-T', SOURCE / 'link.ld', '-o', 'cpu-test.elf',
         'start.o', 'boot.o', 'blob.o'], cwd=out, log=commands)
    return out / 'cpu-test.elf'


def execute(qemu, elf, output, negative, commands, live=False):
    serial_path = output / 'serial.txt'
    serial_args = ['-serial', 'stdio']
    if live:
        # QEMU doubles commas in key/value options. Keep arbitrary output paths literal.
        logfile = str(serial_path).replace(',', ',,')
        serial_args = ['-chardev', f'stdio,id=uart,logfile={logfile},logappend=off',
                       '-serial', 'chardev:uart']
    args = [qemu, '-M', 'virt-11.1,virtualization=on,secure=off', '-cpu', 'cortex-a53',
            '-accel', 'tcg', '-smp', '1', '-m', '128M', '-display', 'none',
            *serial_args, '-monitor', 'none', '-nic', 'none', '-no-reboot',
            '-kernel', str(elf)]
    commands.append(args)
    with subprocess.Popen(args, stdout=None if live else subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True) as process:
        stopped = False
        try:
            stdout, stderr = process.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            stopped = True
            process.terminate()
            try:
                stdout, stderr = process.communicate(timeout=2)
            except subprocess.TimeoutExpired:
                process.kill()
                stdout, stderr = process.communicate()
    if live:
        stdout = serial_path.read_text() if serial_path.exists() else ''
    else:
        serial_path.write_text(stdout)
    (output / 'stderr.txt').write_text(stderr)
    if not live:
        print(stdout, end='')
    return {'passed': validate_output(stdout, negative) and stopped,
            'returncode': process.returncode, 'stopped_by_runner': stopped,
            'elf_sha256': digest(elf), 'negative_control': negative}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True, help='new evidence directory (never overwrite)')
    parser.add_argument('--live', action='store_true', help='show guest serial output as it arrives')
    args = parser.parse_args()
    tools = {name: shutil.which(name) for name in ('clang', 'ld.lld', 'llvm-objcopy', 'qemu-system-aarch64')}
    missing = [name for name, path in tools.items() if not path]
    if missing:
        parser.error('Required tools missing: ' + ', '.join(missing))
    out = args.out.resolve()
    # Create once before any build or run; do not overwrite earlier evidence.
    try:
        out.mkdir(parents=True, exist_ok=False)
    except FileExistsError:
        parser.error('Evidence destination already exists; choose a new --out directory')
    report = {'schema_version': 1, 'environment': 'qemu-tcg-virt-11.1-cortex-a53',
              'apple_executed': False, 'pinephone_executed': False, 'stage2_enabled': False,
              'source_sha256': {str(p.relative_to(ROOT)): digest(p) for p in
                                [*sorted(SOURCE.iterdir()), Path(__file__).resolve()] if p.is_file()},
              'tools': {}, 'commands': [], 'runs': {}}
    try:
        for name, path in tools.items():
            report['tools'][name] = run([path, '--version'], cwd=ROOT, log=report['commands']).splitlines()[0]
        for name, negative in [('normal', False), ('unexpected-fault', True)]:
            if args.live:
                print('\n' + ('Checking unexpected-fault handling (deliberate abort)...' if negative
                               else 'Booting the original 32-bit hello-world diagnostic...'), flush=True)
            directory = out / name
            elf = build(directory, tools, negative, report['commands'])
            report['runs'][name] = execute(tools['qemu-system-aarch64'], elf, directory,
                                          negative, report['commands'], live=args.live)
        report['passed'] = all(r['passed'] for r in report['runs'].values())
    except (OSError, subprocess.CalledProcessError) as error:
        report['passed'] = False
        report['error'] = str(error)
        report['stderr'] = getattr(error, 'stderr', None)
        print(report['error'], file=sys.stderr)
        if report['stderr']:
            print(report['stderr'], file=sys.stderr)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print('CPU experiment:', 'PASS' if report['passed'] else 'FAIL', '| evidence:', out)
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
