#!/usr/bin/env python3
"""Build the original experimental PinePhone XNU IOAudio2 publisher.

The result is a relocatable Thumb object. A kernel-specific binding table is
supplied separately. The publisher has no playback sink and does not execute
Apple code or access physical audio hardware.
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
AUDIO = ROOT / 'platform/native/pinephone-xnu-audio'
SOURCE_PATHS = (
    AUDIO / 'service.c',
    AUDIO / 'service.h',
    AUDIO / 'service-entry.S',
)
COMPILE_PATHS = (
    AUDIO / 'service.c',
    AUDIO / 'service-entry.S',
)
REQUIRED_EXPORTS = {
    'native_audio_parent_start', 'native_audio_play', 'native_audio_stop',
    'native_audio_memory', 'native_audio_free',
    'ahv_audio_service_parent_start_body', 'ahv_audio_service_play_body',
    'ahv_audio_service_stop_body', 'ahv_audio_service_memory_body',
    'ahv_audio_service_free_body',
}
EXPECTED_UNRESOLVED = {'ahv_audio_service_bindings'}
FIRMWARE_ADDRESS = re.compile(r'\b0x[0-9a-fA-F]{7,}\b')
SIMD = re.compile(
    r'\b(?:v(?:ld|st|mov|push|pop|add|sub|mul|mla|mls|fadd|fsub|fmul|'
    r'fdiv|cmp|cvt|dup|tbl|tbx|ext|zip|uzp|trn|and|orr|eor|bsl|ceq|cge|'
    r'cgt|clt|cmtst)[a-z0-9.]*)\b', re.IGNORECASE)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out):
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    source_bytes = {str(path.relative_to(ROOT)): path.read_bytes()
                    for path in SOURCE_PATHS}
    sources_before = {
        relative: hashlib.sha256(contents).hexdigest()
        for relative, contents in source_bytes.items()
    }
    firmware_address_literal_found = any(
        FIRMWARE_ADDRESS.search(contents.decode('utf-8'))
        for contents in source_bytes.values())
    report = {
        'schema_version': 1,
        'passed': False,
        'apple_code_executed': False,
        'xnu_integrated': False,
        'physical_pinephone_executed': False,
        'physical_audio_output': False,
        'component': 'experimental-ioaudio2-publisher-no-playback-sink',
        'target': 'armv8a-none-eabi',
        'cpu': 'cortex-a53',
        'instruction_set': 'Thumb',
        'float_abi': 'soft',
        'simd_enabled': False,
        'fixed_r9': True,
        'firmware_address_literal_found': firmware_address_literal_found,
        'expected_unresolved_symbols': sorted(EXPECTED_UNRESOLVED),
        'source_sha256': sources_before,
        'commands': [],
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
            command([programs['clang'], *common, *flags, '-I', AUDIO,
                     '-c', source, '-o', obj])
            objects.append(obj)

        adapter = out / 'audio-service.o'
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
        report['object_path'] = str(adapter)
        report['object_sha256'] = digest(adapter)
        report['object_bytes'] = adapter.stat().st_size
        report['passed'] = (
            REQUIRED_EXPORTS <= defined and
            unresolved == EXPECTED_UNRESOLVED and
            not report['simd_instruction_found'] and
            not report['firmware_address_literal_found'] and
            report['relocatable_elf'] and report['sources_stable'])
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
