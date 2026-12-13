#!/usr/bin/env python3
"""Build the original experimental PinePhone XNU display service.

The result is a relocatable Thumb object. Kernel-specific bindings and
placement are supplied by a separate private integration; this script neither
executes Apple code nor accesses physical display hardware. Physical panel
bindings and cache synchronization must be supplied by the integrator.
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
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from applehv.display_bindings import emit_display_header, validate_display_bindings
from applehv.native_bindings import select_bindings

DISPLAY = ROOT / 'platform/native/pinephone-xnu-display'
SOURCE_PATHS = (
    DISPLAY / 'service.c',
    DISPLAY / 'service.h',
    DISPLAY / 'service-entry.S',
    DISPLAY / 'display.c',
    DISPLAY / 'display.h',
    DISPLAY / 'backlight.c',
    DISPLAY / 'backlight.h',
)
COMPILE_PATHS = (
    DISPLAY / 'service.c',
    DISPLAY / 'service-entry.S',
    DISPLAY / 'display.c',
    DISPLAY / 'backlight.c',
)
REQUIRED_EXPORTS = {
    'native_display_start', 'native_display_stop', 'native_display_setup',
    'native_display_kick', 'native_display_validate', 'native_display_power',
    'native_display_default', 'native_display_register_write',
    'native_display_register_read', 'native_display_tick',
    'native_display_set_properties',
    'native_display_gamma',
    'ahv_display_present',
    'ahv_pinephone_backlight_set',
}
EXPECTED_UNRESOLVED = {'ahv_display_service_bindings'}
SIMD = re.compile(
    r'\b(?:v(?:ld|st|mov|push|pop|add|sub|mul|mla|mls|fadd|fsub|fmul|'
    r'fdiv|cmp|cvt|dup|tbl|tbx|ext|zip|uzp|trn|and|orr|eor|bsl|ceq|cge|'
    r'cgt|clt|cmtst)[a-z0-9.]*)\b', re.IGNORECASE)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out, kernel_sha256=None, build_name=None):
    profile = select_bindings(kernel_sha256, build_name) if kernel_sha256 else None
    if build_name and profile is None:
        raise ValueError('A build name requires an exact kernel hash')
    if profile is not None:
        validate_display_bindings(profile)
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    sources = SOURCE_PATHS
    if profile is not None:
        sources += (DISPLAY / 'pinephone_bindings.c',
                    ROOT / 'applehv/display_bindings.py',
                    ROOT / 'applehv/native_bindings.py',
                    ROOT / 'specs/guest/native-bindings.json')
    expected_unresolved = set() if profile is not None else EXPECTED_UNRESOLVED
    sources_before = {str(path.relative_to(ROOT)): digest(path)
                      for path in sources}
    report = {
        'schema_version': 1,
        'passed': False,
        'apple_code_executed': False,
        'xnu_integrated': False,
        'physical_pinephone_executed': False,
        'component': 'experimental-native-display-service',
        'target': 'armv8a-none-eabi',
        'cpu': 'cortex-a53',
        'instruction_set': 'Thumb',
        'float_abi': 'soft',
        'simd_enabled': False,
        'fixed_r9': True,
        'expected_unresolved_symbols': sorted(expected_unresolved),
        'source_sha256': sources_before,
        'commands': [],
    }
    if profile is not None:
        report['binding_build'] = profile['build']
        report['kernel_sha256'] = profile['kernel_sha256']
        header_path = out / 'display-firmware.h'
        header_path.write_text(emit_display_header(profile))
        report['binding_header_sha256'] = digest(header_path)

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
            command([programs['clang'], *common, *flags, '-I', DISPLAY,
                     '-c', source, '-o', obj])
            objects.append(obj)

        if profile is not None:
            obj = out / 'pinephone_bindings.c.o'
            command([programs['clang'], *common, *c_flags, '-I', DISPLAY,
                     '-include', header_path, '-c', DISPLAY / 'pinephone_bindings.c',
                     '-o', obj])
            objects.append(obj)

        adapter = out / 'display-service.o'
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
                         for path in sources}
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
            unresolved == expected_unresolved and
            not report['simd_instruction_found'] and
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
    parser.add_argument('--kernel-sha256')
    parser.add_argument('--build')
    args = parser.parse_args()
    result = build(args.out, args.kernel_sha256, args.build)
    print(json.dumps({key: value for key, value in result.items()
                      if key != 'commands'}, indent=2))
    sys.exit(0 if result['passed'] else 1)
