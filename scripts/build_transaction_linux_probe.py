#!/usr/bin/env python3
"""Build original synthetic transaction tests as static AArch64 Linux probes.

No device IO, firmware, native VM bindings or persistent storage access.
The companion negative control deliberately fails an assertion.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCES = (
    ROOT / 'tests/activation_patch_test.c',
    ROOT / 'platform/native/pinephone-xnu-compat/activation_patch.c',
    ROOT / 'platform/native/pinephone-xnu-compat/activation_patch.h',
    Path(__file__).resolve(),
)
RUNTIME = r'''
#include <stddef.h>
static long call(long number, long a, long b, long c) {
    register long x8 __asm__("x8") = number;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static size_t length(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }
static void output(const char *s) {
    size_t n = length(s);
    while (n) {
        long written = call(64, 1, (long)s, n);
        if (written <= 0) { call(93, 2, 0, 0); for (;;) {} }
        s += written; n -= written;
    }
}
int puts(const char *s) { output(s); output("\n"); return 0; }
void *memcpy(void *out, const void *in, size_t n) {
    unsigned char *d = out; const unsigned char *s = in;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return out;
}
void *memset(void *out, int value, size_t n) {
    unsigned char *d = out;
    for (size_t i = 0; i < n; ++i) d[i] = (unsigned char)value;
    return out;
}
__attribute__((noreturn)) void probe_assert(const char *condition) {
    output("TRANSACTION_PROBE_ASSERT_FAIL: "); puts(condition);
    call(93, 1, 0, 0); for (;;) {}
}
int main(void);
int probe_entry(void) {
#ifdef PROBE_NEGATIVE_CONTROL
    probe_assert("intentional negative control");
#endif
    return main();
}
'''
START = '''.text
.global _start
.type _start,%function
_start:
    bl probe_entry
    mov x8, #93
    svc #0
1:  b 1b
'''
HEADERS = {
    'assert.h': '#pragma once\nvoid probe_assert(const char *) __attribute__((noreturn));\n#define assert(x) ((x) ? (void)0 : probe_assert(#x))\n',
    'stdio.h': '#pragma once\nint puts(const char *);\n',
    'string.h': '#pragma once\n#include <stddef.h>\nvoid *memcpy(void *, const void *, size_t);\nvoid *memset(void *, int, size_t);\n',
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = {
        'schema_version': 1, 'passed': False,
        'architecture': 'AArch64 Linux userspace',
        'synthetic_vm_callbacks': True,
        'apple_code_included': False, 'physical_executed': False,
        'native_xnu_vm_exercised': False,
        'source_sha256': {str(p.relative_to(ROOT)): digest(p) for p in SOURCES},
        'commands': [], 'binaries': {},
    }
    try:
        clang, nm = shutil.which('clang'), shutil.which('llvm-nm')
        if not clang or not nm or not shutil.which('ld.lld'):
            raise RuntimeError('Clang, LLD and llvm-nm required')
        headers = output / 'include'
        headers.mkdir()
        for name, body in HEADERS.items():
            (headers / name).write_text(body)
        runtime = output / 'runtime.c'
        runtime.write_text(RUNTIME)
        start = output / 'start.S'
        start.write_text(START)
        for name, defines in (('transaction-pass', []),
                              ('transaction-negative', ['-DPROBE_NEGATIVE_CONTROL'])):
            binary = output / name
            command = [clang, '--target=aarch64-linux-gnu', '-mcpu=cortex-a53',
                       '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                       '-fno-unwind-tables', '-fno-pie', '-nostdlib', '-static',
                       '-fuse-ld=lld', '-Wl,-e,_start', '-Os', '-Wall', '-Wextra',
                       '-Werror', '-I', str(headers), '-I', str(SOURCES[1].parent),
                       *defines, str(start), str(runtime), str(SOURCES[0]),
                       str(SOURCES[1]), '-o', str(binary)]
            report['commands'].append(command)
            subprocess.run(command, check=True, capture_output=True, text=True)
            unresolved = subprocess.check_output([nm, '-u', binary], text=True)
            if unresolved.strip():
                raise RuntimeError('unexpected unresolved symbols: ' + unresolved)
            report['binaries'][name] = {'bytes': binary.stat().st_size,
                                        'sha256': digest(binary)}
        report['sources_stable'] = all(
            digest(ROOT / name) == sha for name, sha in report['source_sha256'].items())
        report['passed'] = report['sources_stable']
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        report['error'] = str(error)
        report['tool_stderr'] = getattr(error, 'stderr', None)
    finally:
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    result = build(parser.parse_args().out)
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
