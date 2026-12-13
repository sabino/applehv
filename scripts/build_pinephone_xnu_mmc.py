#!/usr/bin/env python3
"""Build the original PinePhone MMC nub as a relocatable AArch32 object.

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
from applehv.native_bindings import TABLE, emit_storage_layout, select_bindings  # noqa: E402
from applehv.kernel_entry import CONTRACTS  # noqa: E402

STORAGE = ROOT / 'platform/native/pinephone-xnu-storage'
TRANSPORT = ROOT / 'platform/baremetal/pinephone-a32-mmc-probe'
SOURCE_PATHS = (
    TABLE, ROOT / 'applehv/native_bindings.py', ROOT / 'applehv/kernel_entry.py',
    STORAGE / 'layout.c', STORAGE / 'layout.h',
    STORAGE / 'nub.c', STORAGE / 'nub.h', STORAGE / 'nub_entry.S',
    STORAGE / 'complete.S', STORAGE / 'complete.h', STORAGE / 'transfer.c',
    STORAGE / 'transfer.h', STORAGE / 'order.c', STORAGE / 'order.h',
    STORAGE / 'window.c', STORAGE / 'window.h',
    STORAGE / 'cow.c', STORAGE / 'cow.h',
    STORAGE / 'emmc_board.c',
    STORAGE / 'emmc_board.h', STORAGE / 'emmc_transport.c',
    STORAGE / 'emmc_transport.h', TRANSPORT / 'mmc_transport.c',
    TRANSPORT / 'mmc_transport.h',
)
COMPILE_PATHS = (
    STORAGE / 'layout.c',
    STORAGE / 'nub.c', STORAGE / 'nub_entry.S', STORAGE / 'complete.S',
    STORAGE / 'transfer.c', STORAGE / 'order.c', STORAGE / 'window.c',
    STORAGE / 'cow.c',
    STORAGE / 'emmc_board.c',
    STORAGE / 'emmc_transport.c', TRANSPORT / 'mmc_transport.c',
)
REQUIRED_EXPORTS = {'ahv_mmc_nub_bootstrap', 'ahv_mmc_nub_bootstrap_with_layout',
                    'ahv_mmc_read_entry',
                    'ahv_mmc_completion_counter'}
SIMD = re.compile(r'\b(?:vld[1-4]|vst[1-4]|vldr|vstr|vmov|vpush|vpop)\b',
                  re.IGNORECASE)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(out, quiet_transfers=False, size_optimized=False,
          data_write_probe=False, write_delay_ms=0):
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    sources_before = {str(path.relative_to(ROOT)): digest(path)
                      for path in SOURCE_PATHS}
    report = {
        'schema_version': 1, 'passed': False,
        'apple_code_executed': False, 'xnu_integrated': False,
        'physical_pinephone_executed': False,
        'target': 'armv8a-none-eabi', 'c_instruction_set': 'Thumb',
        'completion_instruction_set': 'ARM',
        'float_abi': 'soft', 'fixed_r9': True,
        'trace_transfers': not quiet_transfers,
        'size_optimized': size_optimized,
        'data_write_probe': data_write_probe,
        'write_delay_ms': write_delay_ms,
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
                   '-fno-slp-vectorize', '-Oz' if size_optimized else '-O2',
                   '-Wall', '-Wextra', '-Werror']
        objects = []
        legacy_layout = out / 'legacy_layout.c'
        legacy_layout.write_text(emit_storage_layout(select_bindings(
            CONTRACTS['4A102'].kernel_sha256), 'ahv_mmc_legacy_layout'))
        report['legacy_layout_sha256'] = digest(legacy_layout)
        for source in (*COMPILE_PATHS, legacy_layout):
            obj = out / (source.stem + '.o')
            flags = (['-marm'] if source.name == 'complete.S' else
                     ['-mthumb'] if source.suffix == '.S' else c_flags)
            if size_optimized and source.name == 'mmc_transport.c':
                # Clang -Oz lowers this legacy transport's 64-bit shift to
                # compiler-rt, which is unavailable in the freestanding nub.
                flags = ['-O2' if flag == '-Oz' else flag for flag in flags]
            if source.name == 'nub.c' and quiet_transfers:
                flags = [*flags, '-DAHV_MMC_TRACE_TRANSFERS=0']
            if data_write_probe and source.suffix == '.c':
                flags = [*flags, '-ffunction-sections', '-fdata-sections']
            if data_write_probe and source.name == 'nub.c':
                flags = [*flags, '-DAHV_MMC_DATA_WRITE_PROBE=1']
                if source.name == 'nub.c':
                    flags = [*flags, f'-DAHV_MMC_WRITE_DELAY_MS={write_delay_ms}']
            command([programs['clang'], *common, *flags,
                     '-I', STORAGE, '-I', TRANSPORT,
                     '-c', source, '-o', obj])
            objects.append(obj)
        adapter = out / 'mmc.o'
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
    parser.add_argument('--quiet-transfers', action='store_true',
                        help='omit routine transfer logs and checksum work')
    parser.add_argument('--size-optimized', action='store_true',
                        help='optimize for the fixed-size physical module slot')
    parser.add_argument('--data-write-probe', action='store_true',
                        help='hash data-volume writes at submit and worker copy')
    parser.add_argument('--write-delay-ms', type=int, default=0,
                        help='worker delay for disposable QEMU timing trials')
    options = parser.parse_args()
    if options.write_delay_ms < 0 or (options.write_delay_ms and
                                      not options.data_write_probe):
        parser.error('write delay requires --data-write-probe and nonnegative ms')
    result = build(options.out, quiet_transfers=options.quiet_transfers,
                   size_optimized=options.size_optimized,
                   data_write_probe=options.data_write_probe,
                   write_delay_ms=options.write_delay_ms)
    print(json.dumps({key: value for key, value in result.items()
                      if key != 'commands'}, indent=2))
    sys.exit(0 if result['passed'] else 1)
