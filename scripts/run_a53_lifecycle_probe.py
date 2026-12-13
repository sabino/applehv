#!/usr/bin/env python3
"""Execute original A53 lifecycle/cache/MMU helpers on one QEMU TCG CPU.

Fresh output only. No Apple input, disk, networking, hardware, or real reset.
Cache operands and ordering are checked; physical cache effects are not modeled.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/baremetal/a53-lifecycle'
LIFECYCLE = ROOT / 'platform/native/pinephone-xnu-a53-lifecycle'
CACHE = ROOT / 'platform/native/pinephone-xnu-a53-cache'
MMU = ROOT / 'platform/native/pinephone-xnu-a53-mmu'
PASS_LINES = (
    'COLD_POLICY_ACTUAL_EL2_RECEIPT_PASS',
    'MMU_ENABLE_SWITCH_AND_REJECTION_PASS',
    'CACHE_OPERANDS_AND_PRESERVED_ABI_PASS',
    'WFI_TRAP_PRESERVED_ABI_PASS',
    'COPIED_UNSUPPORTED_RESUME_GUARD_PASS',
    'RESET_HVC_AND_RAM_FALLBACK_PASS',
    'A53_LIFECYCLE_CPU_PASS',
    'QEMU_TCG_ONLY_NO_APPLE_NO_PHYSICAL_CACHE_PROOF',
)


def validate_output(raw, negative=False):
    expected = (*PASS_LINES[:2], 'A53_LIFECYCLE_FAIL') if negative else PASS_LINES
    return tuple(raw.splitlines()) == expected


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=False)
    programs = {name: shutil.which(name) for name in
                ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-objdump', 'qemu-system-aarch64')}
    a32_sources = [SOURCE / 'a32.S', SOURCE / 'probe.c', LIFECYCLE / 'lifecycle.c',
                   LIFECYCLE / 'lifecycle_a32.S', LIFECYCLE / 'reset_a32.S',
                   LIFECYCLE / 'reset_watchdog.c',
                   CACHE / 'cache_enabled_a32.S', MMU / 'short_descriptor_a32.S']
    all_sources = sorted(set([*SOURCE.iterdir(), *a32_sources,
                              LIFECYCLE / 'el2_receipt.S', LIFECYCLE / 'lifecycle.h',
                              LIFECYCLE / 'reset_watchdog.h',
                              CACHE / 'cache_enabled_a32.h', MMU / 'short_descriptor_a32.h',
                              Path(__file__).resolve()]))
    report = {'schema_version': 1, 'passed': False,
              'apple_code_executed': False, 'physical_pinephone_executed': False,
              'physical_cache_effects_validated': False, 'stage2_enabled': False,
              'environment': 'QEMU virt-11.1 Cortex-A53 TCG, one CPU',
              'source_sha256': {str(p.relative_to(ROOT)): digest(p) for p in all_sources},
              'commands': [], 'runs': {}}

    def command(*args, cwd):
        argv = list(map(str, args))
        report['commands'].append(argv)
        return subprocess.run(argv, cwd=cwd, check=True, capture_output=True,
                              text=True).stdout

    try:
        if not all(programs.values()):
            raise RuntimeError('Clang/LLD, LLVM object tools and QEMU are required')
        report['qemu_version'] = command(programs['qemu-system-aarch64'], '--version',
                                         cwd=output).splitlines()[0]
        for name, negative in [('normal', False), ('wrong-cache-count', True)]:
            out = output / name
            out.mkdir()
            objects = []
            for index, source in enumerate(a32_sources):
                obj = out / f'a32-{index}.o'
                command(programs['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                        '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                        '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-O2',
                        '-Wall', '-Wextra', '-Werror', f'-DNEGATIVE_CONTROL={int(negative)}',
                        '-I', SOURCE, '-I', LIFECYCLE, '-I', CACHE, '-I', MMU,
                        '-c', source, '-o', obj, cwd=out)
                objects.append(obj)
            command(programs['ld.lld'], '-T', SOURCE / 'a32.ld', '-o', out / 'a32.elf',
                    *objects, cwd=out)
            (out / 'a32-disassembly.txt').write_text(command(
                programs['llvm-objdump'], '-d', out / 'a32.elf', cwd=out))
            command(programs['llvm-objcopy'], '-O', 'binary', out / 'a32.elf',
                    out / 'a32.bin', cwd=out)
            (out / 'blob.S').write_text('.section .a32_blob, "a"\n.incbin "a32.bin"\n')
            a64_objects = []
            for index, source in enumerate((SOURCE / 'entry.S', LIFECYCLE / 'el2_receipt.S',
                                             out / 'blob.S')):
                obj = out / f'a64-{index}.o'
                command(programs['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                        '-I', SOURCE, '-c', source, '-o', obj, cwd=out)
                a64_objects.append(obj)
            elf = out / 'probe.elf'
            command(programs['ld.lld'], '-T', SOURCE / 'link.ld', '-o', elf,
                    *a64_objects, cwd=out)
            (out / 'el2-disassembly.txt').write_text(command(
                programs['llvm-objdump'], '-d', elf, cwd=out))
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
                        process.kill()
                        stdout, stderr = process.communicate()
            (out / 'serial.txt').write_text(stdout)
            (out / 'stderr.txt').write_text(stderr)
            report['runs'][name] = {'passed': validate_output(stdout, negative),
                                    'negative_control': negative,
                                    'exit_code': process.returncode,
                                    'elf_sha256': digest(elf)}
            print(name + ':\n' + stdout, end='', flush=True)
        report['sources_stable'] = all(digest(ROOT / path) == expected
                                        for path, expected in report['source_sha256'].items())
        report['passed'] = report['sources_stable'] and all(
            result['passed'] for result in report['runs'].values())
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    result = run(parser.parse_args().out)
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
