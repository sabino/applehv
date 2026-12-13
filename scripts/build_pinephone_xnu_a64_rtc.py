#!/usr/bin/env python3
"""Build the original A64 RTC reader and XNU adapter as Thumb EABI objects.

The result is a relocatable original object. It does not link or modify XNU.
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
SOURCE = ROOT / 'platform/native/pinephone-xnu-a64-rtc'
SYMBOLS = ('a64_rtc_map_device', 'a64_rtc_decode_utc', 'a64_rtc_read_utc',
           'a64_xnu_rtc_bootstrap', 'a64_xnu_rtc_get_seconds')
SIMD = re.compile(r'\b(?:vld[1-4]|vst[1-4]|vldr|vstr|vmov|vpush|vpop)\b',
                  re.IGNORECASE)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out):
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    source_paths = (SOURCE / 'rtc.c', SOURCE / 'rtc.h', SOURCE / 'adapter.c')
    report = {
        'schema_version': 1, 'passed': False,
        'apple_code_executed': False, 'xnu_integrated': False,
        'physical_pinephone_executed': False,
        'target': 'armv8a-none-eabi', 'instruction_set': 'Thumb',
        'float_abi': 'soft', 'fixed_r9': True,
        'source_sha256': {str(path.relative_to(ROOT)): digest(path)
                          for path in source_paths},
        'commands': [],
    }

    def command(argv):
        argv = [str(item) for item in argv]
        report['commands'].append(argv)
        return subprocess.run(argv, cwd=out, check=True,
                              capture_output=True, text=True).stdout

    try:
        programs = {name: shutil.which(name) for name in
                    ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump')}
        if not all(programs.values()):
            raise RuntimeError('clang, ld.lld, llvm-nm and llvm-objdump are required')
        common = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                  '-mthumb', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                  '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                  '-fno-pic', '-fno-vectorize', '-fno-slp-vectorize', '-O2',
                  '-Wall', '-Wextra', '-Werror']
        objects = []
        for source in (source_paths[0], source_paths[2]):
            obj = out / (source.stem + '.o')
            command([programs['clang'], *common, '-I', SOURCE, '-c', source,
                     '-o', obj])
            objects.append(obj)
        adapter = out / 'a64-rtc.o'
        command([programs['ld.lld'], '-r', '-o', adapter, *objects])
        symbols = command([programs['llvm-nm'], adapter])
        disassembly = command([programs['llvm-objdump'], '-d', adapter])
        defined = {parts[-1] for line in symbols.splitlines()
                   if len(parts := line.split()) == 3 and parts[1] != 'U'}
        unresolved = {line.split()[-1] for line in symbols.splitlines()
                      if line.split() and ' U ' in f' {line} '}
        global_symbols = command([programs['llvm-nm'], '-g', adapter])
        defined_global = {parts[-1] for line in global_symbols.splitlines()
                          if len(parts := line.split()) == 3 and parts[1] != 'U'}
        report['defined_symbols'] = sorted(defined)
        report['defined_global_symbols'] = sorted(defined_global)
        report['unresolved_symbols'] = sorted(unresolved)
        report['simd_instruction_found'] = bool(SIMD.search(disassembly))
        report['adapter_sha256'] = digest(adapter)
        report['adapter_bytes'] = adapter.stat().st_size
        report['passed'] = (set(SYMBOLS) <= defined_global and not unresolved and
                            not report['simd_instruction_found'])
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
