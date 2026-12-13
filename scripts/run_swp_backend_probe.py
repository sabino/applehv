#!/usr/bin/env python3
"""Run the original bounded SWP backend at A32 EL1 with real EL0 traps.

QEMU TCG only; fresh output, no firmware, block device, NIC or physical access.
QEMU executes SWP natively and omits short-PAR cache attributes: the original
fixture explicitly supplies the SWP trap frame and PAR attribute fields.
AT permission checks and LDREX/STREX run on the emulated CPU. The original
abort stub models COW ordering and does not execute Apple VM code.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/swp-backend'
COMPAT = ROOT / 'platform/native/pinephone-xnu-compat'
LIFECYCLE = ROOT / 'platform/native/pinephone-xnu-a53-lifecycle'
COMMON_LINES = ('RAW_PAR_REJECTED_PASS', 'RUNTIME_GATE_PASS', 'FALSE_CONDITION_PASS')
FINAL_LINES = ('FRAME_MASKS_BRIDGE_ABI_PASS', 'SYNTHETIC_SWP_TRAP_AND_PAR_ATTRIBUTES',
               'SWP_BACKEND_CPU_PASS',
               'QEMU_TCG_ONLY_NO_APPLE_NO_PHYSICAL_EXECUTION')
NORMAL_LINES = ('WORD_BYTE_EXCHANGE_PASS', 'READONLY_UNMAPPED_KERNEL_FAULT_PASS',
                'COW_OUTSIDE_CRITICAL_RETRY_PASS', 'ATTRIBUTES_RAM_FALLBACK_PASS')
REGISTERS = {'MIDR': 0x410fd034, 'HCR': 0, 'CPTR': 0x33ff, 'HSTR': 0,
             'SCTLR': 0x00c5183d, 'TTBCR': 2, 'PAR_RW': 0x40500200,
             'PAR_RO_WRITE': 0x1b, 'PAR_UNMAPPED': 0xb}


def validate_output(raw, variant):
    values = {}
    markers = []
    for line in raw.splitlines():
        match = re.fullmatch(r'([A-Z_]+)=([0-9a-f]{8})', line)
        if match:
            if match[1] in values:
                return False
            values[match[1]] = int(match[2], 16)
        else:
            markers.append(line)
    if values != REGISTERS:
        return False
    if variant == 'unexpected-undefined':
        return tuple(markers) == COMMON_LINES + ('SWP_BACKEND_FAIL=UNEXPECTED_UNDEF_FALLBACK',)
    middle = ('BOUNDED_RETRY_FRAME_PASS',) if variant == 'forced-retry' else NORMAL_LINES
    return tuple(markers) == COMMON_LINES + middle + FINAL_LINES


def validate_exclusive_disassembly(raw, forced=False):
    """Check actual machine-code adjacency/operands, not just source text."""
    block = raw.split('<ahv_swp_exclusive>:', 1)
    if len(block) != 2:
        return False
    block = re.split(r'\n[0-9a-f]+ <', block[1], maxsplit=1)[0]
    insns = []
    for line in block.splitlines():
        match = re.match(r'\s*[0-9a-f]+:\s+(?:[0-9a-f]{8}|(?:[0-9a-f]{2}\s+){4})\s+(.*)', line)
        if match:
            insns.append(match[1].split('@')[0].strip())
    pairs = 0
    for index, instruction in enumerate(insns):
        if re.match(r'ldrexb?\s', instruction):
            byte = instruction.startswith('ldrexb')
            wanted = 'strexb' if byte else 'strex'
            following = insns[index + 1:index + 3]
            if not re.fullmatch(r'ldrexb?\s+r6, \[r0\]', instruction):
                return False
            if forced:
                if not following or following[0] != 'clrex':
                    return False
                following = following[1:]
            if not following or not re.fullmatch(wanted + r'\s+r12, r1, \[r0\]', following[0]):
                return False
            pairs += 1
    return pairs == 2 and not re.search(r'\b(?:blx?|v\w+)\s', '\n'.join(insns))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=False)
    programs = {name: shutil.which(name) for name in
                ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump', 'qemu-system-aarch64')}
    c_sources = [COMPAT / name for name in ('swp_backend.c', 'swp_platform_a53.c',
        'swp_bridge.c', 'swp_emulate.c', 'undef_probe.c')] + [LIFECYCLE / 'lifecycle.c', SOURCE / 'probe.c']
    a32_sources = [SOURCE / 'a32.S', COMPAT / 'swp_backend_a32.S',
                   COMPAT / 'swp_bridge_a32.S', LIFECYCLE / 'lifecycle_a32.S']
    sources = sorted(set([*SOURCE.iterdir(), *c_sources, *a32_sources,
        *COMPAT.glob('swp_*.h'), COMPAT / 'undef_probe.h', LIFECYCLE / 'lifecycle.h',
        LIFECYCLE / 'el2_receipt.S', Path(__file__).resolve()]))
    report = {'schema_version': 1, 'passed': False, 'apple_code_executed': False,
              'physical_pinephone_executed': False, 'stage2_enabled': False,
              'environment': 'QEMU virt-11.1 Cortex-A53 TCG, one CPU',
              'swp_exception_origin': 'fixture UDF, saved PC redirected to original SWP word',
              'par_cache_attributes': 'synthetic from original fixture section descriptors only',
              'real_cpu_checks': ['ATS1CUR/ATS1CUW permissions and PA', 'LDREX/STREX word and byte',
                                  'IRQ/FIQ masks', 'exception frame and bridge stack/register ABI'],
              'real_swp_trap_verified': False, 'hardware_par_attributes_verified': False,
              'vm_model': 'original probe-only COW/fault stubs; no Apple VM execution',
              'source_sha256': {str(p.relative_to(ROOT)): digest(p) for p in sources},
              'commands': [], 'runs': {}}

    def command(*arguments, cwd):
        argv = list(map(str, arguments)); report['commands'].append(argv)
        return subprocess.run(argv, cwd=cwd, check=True, capture_output=True, text=True).stdout

    try:
        if not all(programs.values()):
            raise RuntimeError('Clang/LLD, LLVM objcopy/objdump and QEMU are required')
        report['tool_versions'] = {name: command(path, '--version', cwd=output).splitlines()[0]
                                   for name, path in programs.items()}
        for variant in ('normal', 'forced-retry', 'unexpected-undefined'):
            out = output / variant; out.mkdir()
            defines = (['-DAHV_SWP_PROBE_FORCE_RETRY=1'] if variant == 'forced-retry' else
                       ['-DAHV_SWP_PROBE_UNEXPECTED_UNDEF=1'] if variant == 'unexpected-undefined' else [])
            objects = []
            for src in c_sources + a32_sources:
                obj = out / (src.stem + '.o'); objects.append(obj)
                flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
                         '-mfloat-abi=soft', '-ffixed-r9', '-ffreestanding', '-fno-builtin',
                         '-fno-stack-protector', '-O2', '-Wall', '-Wextra', '-Werror',
                         '-I', COMPAT, *defines]
                command(programs['clang'], *flags, '-c', src, '-o', obj, cwd=out)
            command(programs['ld.lld'], '--wrap=ahv_swp_translate_user',
                    '-T', SOURCE / 'a32.ld', '-o', out / 'a32.elf', *objects, cwd=out)
            disassembly = command(programs['llvm-objdump'], '-d', out / 'a32.elf', cwd=out)
            (out / 'a32-disassembly.txt').write_text(disassembly)
            loop_ok = validate_exclusive_disassembly(disassembly, variant == 'forced-retry')
            if not loop_ok:
                raise RuntimeError('Exclusive machine-code adjacency check failed in ' + variant)
            command(programs['llvm-objcopy'], '-O', 'binary', out / 'a32.elf', out / 'a32.bin', cwd=out)
            (out / 'blob.S').write_text('.section .a32_blob,"a"\n.incbin "a32.bin"\n')
            a64_objects = []
            for stem, src in [('entry', SOURCE / 'entry.S'), ('blob', out / 'blob.S'),
                              ('receipt', LIFECYCLE / 'el2_receipt.S')]:
                obj = out / (stem + '.o'); a64_objects.append(obj)
                command(programs['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                        '-c', src, '-o', obj, cwd=out)
            elf = out / 'probe.elf'
            command(programs['ld.lld'], '-T', SOURCE / 'link.ld', '-o', elf, *a64_objects, cwd=out)
            argv = [programs['qemu-system-aarch64'], '-M',
                    'virt-11.1,virtualization=on,secure=off', '-cpu', 'cortex-a53',
                    '-accel', 'tcg', '-smp', '1', '-m', '128M', '-display', 'none',
                    '-serial', 'stdio', '-monitor', 'none', '-nic', 'none',
                    '-no-reboot', '-kernel', str(elf)]
            report['commands'].append(argv)
            with subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  text=True) as process:
                try:
                    stdout, stderr = process.communicate(timeout=3)
                except subprocess.TimeoutExpired:
                    process.terminate()
                    try:
                        stdout, stderr = process.communicate(timeout=3)
                    except subprocess.TimeoutExpired:
                        process.kill(); stdout, stderr = process.communicate()
            (out / 'serial.txt').write_text(stdout); (out / 'stderr.txt').write_text(stderr)
            report['runs'][variant] = {'passed': validate_output(stdout, variant),
                'negative_control': variant == 'unexpected-undefined',
                'exclusive_disassembly_passed': loop_ok, 'exit_code': process.returncode,
                'elf_sha256': digest(elf)}
            print(variant + ':\n' + stdout, end='', flush=True)
        report['sources_stable'] = all(digest(ROOT / name) == value
                                      for name, value in report['source_sha256'].items())
        report['passed'] = report['sources_stable'] and all(item['passed'] for item in report['runs'].values())
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error); report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    result = run(parser.parse_args().out)
    print(json.dumps({key: result[key] for key in ('passed', 'runs', 'error', 'tool_stderr')
                      if key in result}, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
