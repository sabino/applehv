#!/usr/bin/env python3
"""Build the original A53 timer adapter as a relocatable AArch32 object.

This does not modify or link an Apple kernel. Final symbol resolution belongs
to a separately reviewed, private kernel integration experiment.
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
SOURCE = ROOT / 'platform/native/pinephone-xnu-a53-timer'
SYMBOLS = ('a53_xnu_timer_init', 'a53_xnu_irq_handler',
           'a53_xnu_irq_registration_apply', 'a53_xnu_irq_registration_init',
           'a53_xnu_get_timebase',
           'a53_xnu_get_decrementer', 'a53_xnu_set_decrementer',
           'a53_xnu_fiq_handler', 'a53_xnu_ns_timer_init',
           'a53_xnu_ns_irq_handler', 'a53_xnu_ns_unexpected_fiq')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out):
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    source_paths = [SOURCE / 'timer.c', SOURCE / 'timebase.S',
                    SOURCE / 'irq-registration.c', SOURCE / 'irq-registration.h',
                    SOURCE / 'timer-ns.c', SOURCE / 'timebase-ns.S']
    report = {'schema_version': 1, 'passed': False,
              'apple_code_executed': False, 'xnu_integrated': False,
              'physical_pinephone_executed': False,
              'source_sha256': {str(path.relative_to(ROOT)): digest(path)
                                for path in source_paths},
              'commands': []}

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
                  '-mfloat-abi=soft', '-mfpu=none']
        c_object, asm_object, adapter = (out / name for name in
                                         ('timer.o', 'timebase.o', 'adapter.o'))
        command([programs['clang'], *common, '-mthumb', '-ffixed-r9', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-fno-pic',
                 '-fno-vectorize', '-fno-slp-vectorize', '-O2', '-Wall',
                 '-Wextra', '-Werror', '-c', source_paths[0], '-o', c_object])
        command([programs['clang'], *common, '-marm', '-c', source_paths[1],
                 '-o', asm_object])
        irq_object = out / 'irq-registration.o'
        command([programs['clang'], *common, '-mthumb', '-ffixed-r9',
                 '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                 '-fno-pic', '-O2', '-Wall', '-Wextra', '-Werror',
                 '-c', source_paths[2], '-o', irq_object])
        ns_objects = []
        for source in source_paths[4:]:
            obj = out / (source.stem + '.o')
            command([programs['clang'], *common,
                     '-marm' if source.suffix == '.S' else '-mthumb', '-ffixed-r9',
                     '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                     '-fno-pic', '-O2', '-Wall', '-Wextra', '-Werror',
                     '-c', source, '-o', obj])
            ns_objects.append(obj)
        command([programs['ld.lld'], '-r', '-o', adapter, c_object, asm_object,
                 irq_object, *ns_objects])
        symbols = command([programs['llvm-nm'], adapter])
        disassembly = command([programs['llvm-objdump'], '-d', adapter])
        defined = {parts[-1] for line in symbols.splitlines()
                   if len(parts := line.split()) == 3 and parts[1] != 'U'}
        unresolved = {line.split()[-1] for line in symbols.splitlines()
                      if line.split() and ' U ' in f' {line} '}
        report['defined_symbols'] = sorted(defined)
        report['unresolved_symbols'] = sorted(unresolved)
        report['adapter_sha256'] = digest(adapter)
        report['adapter_bytes'] = adapter.stat().st_size
        report['simd_instruction_found'] = bool(re.search(
            r'\b(?:vld[1-4]|vst[1-4]|vldr|vstr|vmov|vpush|vpop)\b',
            disassembly, re.IGNORECASE))
        report['passed'] = (set(SYMBOLS) <= defined and
                            unresolved == {'xnu_decrementer_entry',
                                           'xnu_cpu_signal_handler'} and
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
