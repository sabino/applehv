#!/usr/bin/env python3
"""Execute the original partition-policy shim with synthetic A32 callers only."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.kernel_entry import CONTRACTS  # noqa: E402
from applehv.native_bindings import select_bindings  # noqa: E402
from applehv.partition_policy import emit_partition_policy_header  # noqa: E402

SOURCE = ROOT / 'platform/baremetal/partition-policy'
BOOT = ROOT / 'platform/baremetal/spinlock-cpu'
NATIVE = ROOT / 'platform/native/pinephone-xnu-storage'
PASS_LINES = ('PARTITION_POLICY_640_CASES_PASS',
              'PARTITION_POLICY_REGISTERS_LR_APSR_STACK_PASS',
              'PARTITION_POLICY_BOTH_STACK_ALIGNMENTS_PASS',
              'PARTITION_POLICY_DIAGNOSTICS_SATURATION_PASS',
              'QEMU_TCG_ONLY_NO_APPLE_NO_DISK_NO_PHYSICAL_EXECUTION')


def validate_output(output, negative=False):
    return output.splitlines() == (['PARTITION_POLICY_CPU_FAIL'] if negative else list(PASS_LINES))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=False)
    tools = {name: shutil.which(name) for name in ('clang', 'ld.lld', 'llvm-objcopy', 'qemu-system-aarch64')}
    sources = [SOURCE / 'probe.c', SOURCE / 'probe.S', NATIVE / 'partition_policy.c',
               NATIVE / 'partition_policy.S', NATIVE / 'partition_policy.h',
               BOOT / 'entry.S', BOOT / 'a32.ld', BOOT / 'link.ld',
               ROOT / 'applehv/partition_policy.py', ROOT / 'specs/guest/native-bindings.json',
               Path(__file__).resolve()]
    report = {'schema_version': 1, 'passed': False, 'apple_code_executed': False,
              'disk_attached': False, 'physical_pinephone_executed': False,
              'environment': 'QEMU virt-11.1 Cortex-A53 TCG, one CPU, A32 supervisor',
              'source_sha256': {str(p.relative_to(ROOT)): digest(p) for p in sources},
              'commands': [], 'runs': {}}

    def command(arguments, cwd):
        argv = list(map(str, arguments)); report['commands'].append(argv)
        return subprocess.run(argv, cwd=cwd, check=True, capture_output=True, text=True).stdout

    try:
        if not all(tools.values()):
            raise RuntimeError('Clang/LLD, llvm-objcopy and QEMU are required')
        for build, negative in [('4A102', False), ('7E18', False), ('7E18', True)]:
            name = build + ('-wrong-slot-control' if negative else '')
            out = output / name; out.mkdir()
            profile = select_bindings(CONTRACTS[build].kernel_sha256)
            header = emit_partition_policy_header(profile)
            # A deliberate synthetic-only fault: store into attributes rather
            # than writable. The independent frame check must reject it.
            if negative:
                header = header.replace('AHV_PARTITION_WRITABLE_STACK_OFFSET 0x14',
                                        'AHV_PARTITION_WRITABLE_STACK_OFFSET 0xc')
            binding = out / 'bindings.h'; binding.write_text(header)
            common = [tools['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                      '-mthumb', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                      '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fno-pic',
                      '-O2', '-Wall', '-Wextra', '-Werror', '-I', NATIVE,
                      '-include', binding, '-DAHV_PARTITION_POLICY_DIAGNOSTICS=1']
            objects = []
            for stem, source in [('probe-c', SOURCE / 'probe.c'), ('probe-asm', SOURCE / 'probe.S'),
                                 ('policy-c', NATIVE / 'partition_policy.c'),
                                 ('policy-asm', NATIVE / 'partition_policy.S')]:
                target = out / (stem + '.o'); objects.append(target)
                command([*common, '-c', source, '-o', target], out)
            command([tools['ld.lld'], '-T', BOOT / 'a32.ld', '-o', out / 'a32.elf', *objects], out)
            command([tools['llvm-objcopy'], '-O', 'binary', out / 'a32.elf', out / 'a32.bin'], out)
            (out / 'blob.S').write_text('.section .a32_blob, "a"\n.incbin "a32.bin"\n')
            for stem, source in [('entry', BOOT / 'entry.S'), ('blob', out / 'blob.S')]:
                command([tools['clang'], '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                         '-c', source, '-o', out / (stem + '.o')], out)
            elf = out / 'probe.elf'
            command([tools['ld.lld'], '-T', BOOT / 'link.ld', '-o', elf,
                     out / 'entry.o', out / 'blob.o'], out)
            argv = [tools['qemu-system-aarch64'], '-M', 'virt-11.1,virtualization=on,secure=off',
                    '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
                    '-display', 'none', '-serial', 'stdio', '-monitor', 'none',
                    '-nic', 'none', '-no-reboot', '-kernel', str(elf)]
            report['commands'].append(argv)
            stopped = False
            with subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as process:
                try:
                    stdout, stderr = process.communicate(timeout=3)
                except subprocess.TimeoutExpired:
                    stopped = True
                    process.terminate()
                    try:
                        stdout, stderr = process.communicate(timeout=2)
                    except subprocess.TimeoutExpired:
                        process.kill(); stdout, stderr = process.communicate()
            (out / 'serial.txt').write_text(stdout)
            (out / 'stderr.txt').write_text(stderr)
            report['runs'][name] = {'passed': stopped and validate_output(stdout, negative),
                'negative_control': negative, 'exit_code': process.returncode,
                'elf_sha256': digest(elf), 'bindings_sha256': digest(binding),
                'normal_fixture_changes_only_resume_relocation': not negative,
                'incoming_stack_alignments_modulo_8': [0, 4], 'positive_cases': 0 if negative else 640}
            print(name + ':\n' + stdout, end='', flush=True)
        report['sources_stable'] = all(digest(ROOT / name) == value for name, value in report['source_sha256'].items())
        report['passed'] = report['sources_stable'] and all(item['passed'] for item in report['runs'].values())
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    output = parser.parse_args().out
    result = run(output)
    print(json.dumps({'passed': result['passed'], 'report': str(output / 'report.json'),
                      'runs': result['runs'], 'error': result.get('error')}, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
