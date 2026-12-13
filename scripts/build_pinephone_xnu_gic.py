#!/usr/bin/env python3
"""Cross-build an original, unbound 4A102 GIC provider; no kernel input."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-gic'
FILES = ('gic_core.c', 'gic_core.h', 'provider.c', 'provider.h',
         'provider_entry.S')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out):
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'xnu_integrated': False, 'physical_executed': False,
              'source_sha256': {str((SOURCE / name).relative_to(ROOT)):
                                digest(SOURCE / name) for name in FILES},
              'commands': []}

    def command(args):
        args = list(map(str, args))
        report['commands'].append(args)
        return subprocess.run(args, check=True, capture_output=True,
                              text=True, cwd=out).stdout

    try:
        programs = {name: shutil.which(name) for name in
                    ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump')}
        if not all(programs.values()):
            raise RuntimeError('AArch32 LLVM tools are required')
        common = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                  '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                  '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                  '-fno-pic', '-O2', '-Wall', '-Wextra', '-Werror']
        objects = []
        for name in ('gic_core.c', 'provider.c', 'provider_entry.S'):
            obj = out / (Path(name).stem + '.o')
            command([programs['clang'], *common,
                     '-marm' if name.endswith('.S') else '-mthumb',
                     '-c', SOURCE / name, '-o', obj])
            objects.append(obj)
        adapter = out / 'gic-provider.o'
        command([programs['ld.lld'], '-r', '-o', adapter, *objects])
        nm = command([programs['llvm-nm'], adapter])
        dis = command([programs['llvm-objdump'], '-d', adapter])
        unresolved = [line.split()[-1] for line in nm.splitlines()
                      if ' U ' in f' {line} ']
        expected = {'ahv_gic_provider_bootstrap', 'ahv_gic_probe',
                    'ahv_gic_start_entry', 'ahv_gic_unsupported_entry'}
        defined = {parts[-1] for line in nm.splitlines()
                   if len(parts := line.split()) == 3 and parts[1] != 'U'}
        report.update({'adapter_sha256': digest(adapter),
                       'adapter_bytes': adapter.stat().st_size,
                       'unresolved_symbols': unresolved,
                       'defined_symbols': sorted(defined),
                       'simd_found': bool(re.search(
                           r'\b(?:vld[1-4]|vst[1-4]|vldr|vstr|vmov|vpush|vpop)\b',
                           dis, re.IGNORECASE))})
        report['passed'] = (not unresolved and expected <= defined and
                            not report['simd_found'])
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error)
        report['stderr'] = getattr(error, 'stderr', None)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    result = build(parser.parse_args().out)
    print(json.dumps({k: v for k, v in result.items() if k != 'commands'},
                     indent=2))
    sys.exit(0 if result['passed'] else 1)
