#!/usr/bin/env python3
"""Build the original native software AES adapter and known-answer probe as a relocatable AArch32 object.

This only compiles original platform code. Kernel bindings and final placement
belong to a separately reviewed private integration experiment.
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
sys.path.insert(0, str(ROOT))
from applehv.native_bindings import TABLE, emit_aes_layout, select_bindings  # noqa: E402
from applehv.kernel_entry import CONTRACTS  # noqa: E402

CRYPTO = ROOT / 'platform/native/pinephone-xnu-crypto'
SOURCE_PATHS = (TABLE, ROOT / 'applehv/native_bindings.py', ROOT / 'applehv/kernel_entry.py',
                CRYPTO / 'layout.c', CRYPTO / 'layout.h',
                CRYPTO / 'aes.c', CRYPTO / 'aes.h', CRYPTO / 'service.c',
                CRYPTO / 'service.h', CRYPTO / 'entry.S',
                ROOT / 'tests/native_aes_kat.c', ROOT / 'tests/native_aes_service_probe.c')
COMPILE_PATHS = (CRYPTO / 'layout.c', CRYPTO / 'aes.c', CRYPTO / 'service.c', CRYPTO / 'entry.S',
                 ROOT / 'tests/native_aes_kat.c', ROOT / 'tests/native_aes_service_probe.c')
REQUIRED_EXPORTS = {'ahv_aes_cbc', 'ahv_aes_known_answer_test',
                    'ahv_aes_service_bootstrap_entry',
                    'ahv_aes_service_bootstrap_with_layout_entry',
                    'ahv_aes_service_known_answer_test_with_layout',
                    'ahv_aes_service_known_answer_test'}
SIMD = re.compile(r'\b(?:vld[1-4]|vst[1-4]|vldr|vstr|vmov|vpush|vpop)\b',
                  re.IGNORECASE)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out):
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    sources_before = {str(path.relative_to(ROOT)): digest(path)
                      for path in SOURCE_PATHS}
    report = {
        'schema_version': 1, 'passed': False,
        'apple_code_executed': False, 'xnu_integrated': False,
        'physical_pinephone_executed': False,
        'target': 'armv8a-none-eabi', 'c_instruction_set': 'Thumb',
        'probe': 'NIST SP 800-38A CBC; no cipher implementation copied',
        'float_abi': 'soft', 'fixed_r9': True,
        'source_sha256': sources_before, 'commands': [],
    }

    def command(argv):
        argv = [str(arg) for arg in argv]
        report['commands'].append(argv)
        return subprocess.run(argv, cwd=out, check=True,
                              capture_output=True, text=True).stdout

    try:
        programs = {name: shutil.which(name) for name in
                    ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-readelf')}
        if not all(programs.values()):
            raise RuntimeError('clang, ld.lld, llvm-nm, llvm-objdump and '
                               'llvm-readelf are required')
        common = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                  '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9']
        c_flags = ['-mthumb', '-ffreestanding', '-fno-builtin',
                   '-fno-stack-protector', '-fno-pic', '-fno-vectorize',
                   '-fno-slp-vectorize', '-O2', '-Wall', '-Wextra', '-Werror']
        objects = []
        legacy_layout = out / 'legacy_layout.c'
        legacy_layout.write_text(emit_aes_layout(select_bindings(
            CONTRACTS['4A102'].kernel_sha256), 'ahv_aes_legacy_layout'))
        report['legacy_layout_sha256'] = digest(legacy_layout)
        for source in (*COMPILE_PATHS, legacy_layout):
            obj = out / (source.stem + '.o')
            flags = ['-mthumb'] if source.suffix == '.S' else c_flags
            command([programs['clang'], *common, *flags,
                     '-I', CRYPTO,
                     '-c', source, '-o', obj])
            objects.append(obj)
        adapter = out / 'crypto.o'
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
        report['adapter_sha256'] = digest(adapter)
        report['adapter_bytes'] = adapter.stat().st_size
        report['passed'] = (REQUIRED_EXPORTS <= defined and not unresolved and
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
