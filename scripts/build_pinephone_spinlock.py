#!/usr/bin/env python3
"""Cross-build the original helper, installer and launch wrapper; no device IO."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-compat'
FILES = ('spinlock_install.c', 'spinlock_install.h', 'spinlock_atomic.S',
         'spinlock_launch.c', 'spinlock_launch.h')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'apple_code_executed': False, 'physical_pinephone_executed': False,
              'source_sha256': {name: digest(SOURCE / name) for name in FILES},
              'commands': []}
    try:
        programs = {name: shutil.which(name) for name in
                    ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-objcopy')}
        if not all(programs.values()):
            raise RuntimeError('Clang/LLD and LLVM binary tools are required')

        def run(*args):
            argv = list(map(str, args)); report['commands'].append(argv)
            return subprocess.run(argv, cwd=output, check=True,
                                  capture_output=True, text=True).stdout

        common = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                  '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                  '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                  '-fno-pic', '-fno-unwind-tables', '-Os',
                  '-Wall', '-Wextra', '-Werror', '-I', SOURCE]
        run(programs['clang'], *common, '-mthumb', '-c',
            SOURCE / FILES[0], '-o', output / 'installer.o')
        run(programs['clang'], *common, '-marm', '-c',
            SOURCE / FILES[2], '-o', output / 'atomic.o')
        run(programs['clang'], *common, '-mthumb', '-c',
            SOURCE / 'spinlock_launch.c', '-o', output / 'launch.o')
        run(programs['ld.lld'], '-r', '-o', output / 'spinlock.o',
            output / 'installer.o', output / 'atomic.o', output / 'launch.o')
        unresolved = run(programs['llvm-nm'], '-u', output / 'spinlock.o')
        exported = {line.split()[-1] for line in
                    run(programs['llvm-nm'], '-g', '--defined-only',
                        output / 'spinlock.o').splitlines() if line.split()}
        run(programs['llvm-objcopy'], '-O', 'binary',
            '--only-section=.rodata.ahv_spinlock', output / 'atomic.o',
            output / 'atomic.bin')
        asm = run(programs['llvm-objdump'], '-D', '--section=.rodata.ahv_spinlock',
                  output / 'atomic.o')
        (output / 'atomic.disassembly.txt').write_text(asm)
        raw = (output / 'atomic.bin').read_bytes()
        report.update({'helper_bytes': len(raw), 'helper_sha256': digest(output / 'atomic.bin'),
                       'object_sha256': digest(output / 'spinlock.o'),
                       'exported_symbols': sorted(exported),
                       'unresolved_symbols': unresolved.splitlines(),
                       'sources_stable': all(digest(SOURCE / n) == h for n, h in report['source_sha256'].items())})
        report['passed'] = (not unresolved.strip() and len(raw) == 44 and
                            {'ahv_spinlock_install', 'ahv_spinlock_launch_call'} <= exported and
                            raw[-4:] == bytes(4) and report['sources_stable'] and
                            'ldrex' in asm and 'strex' in asm and 'swp' not in asm)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    result = build(parser.parse_args().out)
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
