#!/usr/bin/env python3
"""Cross-build the generic activation patch transaction; no device I/O."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-compat'
FILES = ('activation_patch.c', 'activation_patch.h')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = {
        'schema_version': 1,
        'passed': False,
        'apple_code_included': False,
        'apple_code_executed': False,
        'physical_pinephone_executed': False,
        'source_sha256': {name: digest(SOURCE / name) for name in FILES},
        'commands': [],
    }
    try:
        programs = {name: shutil.which(name) for name in ('clang', 'llvm-nm')}
        if not all(programs.values()):
            raise RuntimeError('Clang and llvm-nm are required')

        def run(*args):
            argv = list(map(str, args))
            report['commands'].append(argv)
            return subprocess.run(argv, cwd=output, check=True,
                                  capture_output=True, text=True).stdout

        common = [
            '--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-mthumb',
            '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
            '-fno-builtin', '-fno-stack-protector', '-fno-pic',
            '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
            '-I', SOURCE,
        ]
        object_path = output / 'activation_patch.o'
        run(programs['clang'], *common, '-c', SOURCE / FILES[0],
            '-o', object_path)
        unresolved = run(programs['llvm-nm'], '-u', object_path)
        exported = {
            line.split()[-1] for line in
            run(programs['llvm-nm'], '-g', '--defined-only', object_path).splitlines()
            if line.split()
        }
        report.update({
            'object_bytes': object_path.stat().st_size,
            'object_sha256': digest(object_path),
            'exported_symbols': sorted(exported),
            'unresolved_symbols': unresolved.splitlines(),
            'sources_stable': all(
                digest(SOURCE / name) == value
                for name, value in report['source_sha256'].items()),
        })
        report['passed'] = (
            not unresolved.strip() and
            'ahv_activation_patch_install' in exported and
            report['sources_stable'] and
            not report['apple_code_included']
        )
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
