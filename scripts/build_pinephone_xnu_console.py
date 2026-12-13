#!/usr/bin/env python3
"""Build the original PinePhone XNU console tee as a relocatable object.

Only original C and assembly are compiled. The caller supplies the private
console bindings and kernel placement in a separate reviewed integration.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
CONSOLE = ROOT / 'platform/native/pinephone-xnu-console'
SOURCE_PATHS = (CONSOLE / 'console.c', CONSOLE / 'console.h',
                CONSOLE / 'entry.S')
COMPILE_PATHS = (CONSOLE / 'console.c', CONSOLE / 'entry.S')
REQUIRED_EXPORTS = {'ahv_console_tee_entry', 'ahv_console_tee_putc',
                    'ahv_console_tee_dispatch'}
EXPECTED_UNRESOLVED = {'ahv_console_tee_bindings'}
SIMD = re.compile(r'\b(?:vld[1-4]|vst[1-4]|vldr|vstr|vmov|vpush|vpop)\b',
                  re.IGNORECASE)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out):
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    sources_before = {str(path.relative_to(ROOT)): digest(path)
                      for path in SOURCE_PATHS}
    report = {
        'schema_version': 1, 'passed': False,
        'apple_code_executed': False, 'xnu_integrated': False,
        'physical_pinephone_executed': False,
        'target': 'armv8a-none-eabi', 'cpu': 'cortex-a53',
        'instruction_set': 'Thumb', 'float_abi': 'soft',
        'simd_enabled': False, 'fixed_r9': True,
        'expected_unresolved_symbols': sorted(EXPECTED_UNRESOLVED),
        'source_sha256': sources_before, 'commands': [],
    }

    def command(argv):
        argv = [str(argument) for argument in argv]
        report['commands'].append(argv)
        return subprocess.run(argv, cwd=out, check=True,
                              capture_output=True, text=True).stdout

    try:
        programs = {name: shutil.which(name) for name in
                    ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump',
                     'llvm-readelf')}
        if not all(programs.values()):
            raise RuntimeError('clang, ld.lld, llvm-nm, llvm-objdump and '
                               'llvm-readelf are required')

        common = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                  '-mthumb', '-mfloat-abi=soft', '-mfpu=none',
                  '-ffixed-r9']
        c_flags = ['-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                   '-fno-pic', '-fno-vectorize', '-fno-slp-vectorize',
                   '-O2', '-Wall', '-Wextra', '-Werror']
        objects = []
        for source in COMPILE_PATHS:
            obj = out / (source.name + '.o')
            flags = c_flags if source.suffix == '.c' else []
            command([programs['clang'], *common, *flags, '-I', CONSOLE,
                     '-c', source, '-o', obj])
            objects.append(obj)

        adapter = out / 'console.o'
        command([programs['ld.lld'], '-r', '-o', adapter, *objects])
        symbols = command([programs['llvm-nm'], '-g', adapter])
        disassembly = command([programs['llvm-objdump'], '-d', adapter])
        header = command([programs['llvm-readelf'], '-h', adapter])
        defined = set()
        unresolved = set()
        for line in symbols.splitlines():
            parts = line.split()
            if len(parts) == 2 and parts[0] == 'U':
                unresolved.add(parts[1])
            elif len(parts) == 3 and parts[1].upper() != 'U':
                defined.add(parts[2])

        sources_after = {str(path.relative_to(ROOT)): digest(path)
                         for path in SOURCE_PATHS}
        report['sources_stable'] = sources_after == sources_before
        report['defined_global_symbols'] = sorted(defined)
        report['unresolved_symbols'] = sorted(unresolved)
        report['simd_instruction_found'] = bool(SIMD.search(disassembly))
        report['relocatable_elf'] = bool(re.search(
            r'^\s*Type:\s+REL\b', header, re.MULTILINE))
        report['object_sha256'] = digest(adapter)
        report['object_bytes'] = adapter.stat().st_size
        report['passed'] = (REQUIRED_EXPORTS <= defined and
                            unresolved == EXPECTED_UNRESOLVED and
                            not report['simd_instruction_found'] and
                            report['relocatable_elf'] and
                            report['sources_stable'])
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    result = build(parser.parse_args().out)
    print(json.dumps({key: value for key, value in result.items()
                      if key != 'commands'}, indent=2))
    sys.exit(0 if result['passed'] else 1)
