#!/usr/bin/env python3
"""Build an isolated early-WDOG initializer/timer candidate; no device access."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.trial_watchdog_bindings import (TABLE, INITIALIZER_BASE, a64_branch,
                                           verify_trial_watchdog, verify_initializer)
from scripts.patch_pinephone_xnu_watchdog_irq import branch_link, thumb_branch


def sha(data):
    return hashlib.sha256(data).hexdigest()


def build(initializer_path, out, *, profile=None, kernel_path=None,
          module_path=None, stall_before_xnu=False, unattended_seconds=None):
    if unattended_seconds is not None and (type(unattended_seconds) is not int or
            not 1 <= unattended_seconds <= 3600 or stall_before_xnu):
        raise ValueError('Unattended runtime lease requires 1..3600 seconds and XNU')
    out = Path(out).resolve()
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        raise ValueError('Trial watchdog output must be new under work/')
    original = Path(initializer_path).read_bytes()
    table = json.loads(TABLE.read_text())
    init = verify_initializer(original, table=table)
    selected = None
    if not stall_before_xnu:
        if not profile or not kernel_path or not module_path:
            raise ValueError('Runtime trial requires exact kernel and timer inputs')
        kernel = Path(kernel_path).read_bytes()
        module = Path(module_path).read_bytes()
        selected = verify_trial_watchdog(profile, original, kernel, module,
                                         trial=True, table=table)
    out.mkdir(parents=True)
    commands = []

    def run(*args):
        command = list(map(str, args)); commands.append(command)
        return subprocess.check_output(command, stderr=subprocess.STDOUT, cwd=ROOT)

    entry_source = ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff/trial_watchdog_entry.S'
    begin, end = init['slot']
    linker = out / 'entry.ld'
    linker.write_text('SECTIONS { . = ' + hex(INITIALIZER_BASE + begin) +
        '; .text : { *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment*) } }\n' +
        'ahv_trial_initializer_resume = 0x40080040;\n' +
        'ASSERT(SIZEOF(.text) <= ' + str(end - begin) + ', "trial entry overflow")\n')
    run('clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
        *(['-DAHV_TRIAL_WDOG_STALL_PROBE=1'] if stall_before_xnu else []),
        '-c', entry_source, '-o', out / 'entry.o')
    run('ld.lld', '-T', linker, '--entry=ahv_trial_watchdog_entry',
        '-o', out / 'entry.elf', out / 'entry.o')
    if run('llvm-nm', '-u', out / 'entry.elf').strip():
        raise ValueError('Unresolved trial initializer symbol')
    run('llvm-objcopy', '-O', 'binary', out / 'entry.elf', out / 'entry.bin')
    code = (out / 'entry.bin').read_bytes()
    if not code or len(code) > end - begin:
        raise ValueError('Trial entry exceeds exact empty slot')
    patched = bytearray(original)
    patched[begin:begin + len(code)] = code
    patched[4:8] = a64_branch(INITIALIZER_BASE + 4, INITIALIZER_BASE + begin)
    (out / 'initializer.bin').write_bytes(patched)
    (out / 'entry.dis').write_bytes(run('llvm-objdump', '-d', out / 'entry.elf'))
    report = dict(passed=True, explicit_trial=True, production_changed=False,
                  physical_executed=False, boot_watchdog_seconds=16,
                  runtime_cutoff_seconds=unattended_seconds, stall_before_xnu=stall_before_xnu,
                  initializer_input_sha256=sha(original), initializer_sha256=sha(patched),
                  initializer_entry_branch_address=hex(INITIALIZER_BASE + 4),
                  initializer_payload_address=hex(INITIALIZER_BASE + begin),
                  initializer_resume_address=hex(init['original_resume']),
                  initializer_payload_bytes=len(code), initializer_payload_sha256=sha(code),
                  initializer_header_unchanged_except_branch=True,
                  input_bindings_sha256=sha(TABLE.read_bytes()))
    source_paths = [entry_source, TABLE, Path(__file__).resolve(),
                    ROOT / 'applehv/trial_watchdog_bindings.py']
    if selected:
        source = ROOT / 'platform/native/pinephone-xnu-input'
        glue = out / 'bindings.c'
        glue.write_text('''#include "trial_watchdog.h"
extern uintptr_t ahv_trial_io_map(uintptr_t, uintptr_t);
extern uintptr_t ahv_trial_map_device(uintptr_t, uintptr_t, uintptr_t, uint32_t);
extern uint32_t ahv_trial_original_timer(void *, AhvTrialMapIo,
    void (*)(void *, const uintptr_t[4], uintptr_t, uint32_t));
extern void ahv_trial_timebase(void *, const uintptr_t[4], uintptr_t, uint32_t);
extern int ahv_trial_serial_select(void);
extern int ahv_trial_print(const char *, ...);
AhvTrialWatchdog ahv_trial_wdog_state;
volatile uint32_t *ahv_trial_wdog_page;
volatile uint32_t ahv_trial_wdog_pets;
int ahv_trial_timer_init(void *cpu) {
''' + ('    (void)ahv_trial_serial_select();\n' if selected['serial_select'] else '') + '''
    if (ahv_trial_watchdog_prepare(&ahv_trial_wdog_state,
                                  ahv_trial_io_map, ahv_trial_map_device)) {
        __asm__ volatile("dsb sy" ::: "memory");
        ahv_trial_wdog_page = ahv_trial_wdog_state.page;
        __asm__ volatile("dsb sy" ::: "memory");
        ahv_trial_print("AHV_TRIAL_WDOG kernel-ready va=%08x cfg=%08x mode=%08x cutoff=off\\n",
            (uint32_t)ahv_trial_wdog_page, ahv_trial_wdog_page[0xb4/4],
            ahv_trial_wdog_page[0xb8/4]);
    } else ahv_trial_print("AHV_TRIAL_WDOG Device admission failed; no IRQ pets\\n");
    return ahv_trial_original_timer(cpu, ahv_trial_io_map, ahv_trial_timebase);
}
''')
        base = selected['module_base']; begin, end = selected['slot']
        addresses = {key: rec['address'] for key, rec in selected['kernel_symbols'].items()}
        bindings = dict(ahv_trial_original_timer=selected['ns_timer_init'],
                        ahv_trial_original_signal=selected['original_signal'],
                        ahv_trial_reboot_status=selected['reboot_status'],
                        ahv_trial_io_map=addresses['io_map'],
                        ahv_trial_map_device=addresses['map_device'],
                        ahv_trial_timebase=addresses['timebase'],
                        ahv_trial_print=addresses['print'])
        if selected['serial_select']:
            bindings['ahv_trial_serial_select'] = selected['serial_select']
        link = out / 'runtime.ld'
        link.write_text('SECTIONS { . = ' + hex(base + begin) +
            '; .text : { *(.text*) *(.rodata*) } . = ALIGN(8); .bss : { *(.bss*) *(COMMON) } ' +
            'ahv_trial_end = .; /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n' +
            '\n'.join(name + ' = ' + hex(value) + ';' for name, value in bindings.items()) +
            '\nASSERT(ahv_trial_end <= ' + hex(base + end) + ', "trial watchdog overflow")\n')
        flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-mfloat-abi=soft',
                 '-mfpu=none', '-ffixed-r9', '-ffreestanding', '-fno-builtin',
                 '-fno-stack-protector', '-fno-pic', '-Os', '-Wall', '-Wextra',
                 '-Werror', '-I', str(source)]
        if unattended_seconds is not None:
            flags.append(f'-DAHV_UNATTENDED_SECONDS={unattended_seconds}')
            text = glue.read_text().replace('cutoff=off', f'cutoff={unattended_seconds}s-unattended')
            glue.write_text(text)
        objects=[]
        runtime_sources = [glue, source / 'trial_watchdog.c', source / 'trial_watchdog_irq.S']
        if unattended_seconds is not None:
            runtime_sources.append(source / 'unattended_watchdog.c')
            source_paths.extend((source / 'unattended_watchdog.c', source / 'unattended_watchdog.h'))
        for path in runtime_sources:
            obj=out / (path.name + '.o');objects.append(obj)
            run('clang', *flags, '-marm' if path.suffix == '.S' else '-mthumb',
                '-c', path, '-o', obj)
        run('ld.lld', '-T', link, '--entry=ahv_trial_timer_init',
            '-o', out / 'runtime.elf', *objects)
        if run('llvm-nm', '-u', out / 'runtime.elf').strip():
            raise ValueError('Unresolved trial timer symbol')
        symbols = {v[2]: int(v[0],16) for line in run('llvm-nm', '-an', out / 'runtime.elf').decode().splitlines()
                   if len(v:=line.split()) == 3}
        run('llvm-objcopy', '-O', 'binary', out / 'runtime.elf', out / 'runtime.bin')
        runtime = (out / 'runtime.bin').read_bytes().ljust(symbols['ahv_trial_end'] - base - begin, b'\0')
        if not runtime or len(runtime) > end - begin:
            raise ValueError('Trial timer payload overflow')
        updated = bytearray(module);updated[begin:end] = runtime + bytes(end - begin - len(runtime))
        offset=selected['timer_init_offset']
        updated[offset:offset+4] = thumb_branch(base + offset, symbols['ahv_trial_timer_init'] | 1)
        offset=selected['irq_signal_offset']
        struct.pack_into('<I',updated,offset,branch_link(base+offset,symbols['ahv_trial_wdog_irq']))
        (out / selected['module_name']).write_bytes(updated)
        (out / 'runtime.dis').write_bytes(run('llvm-objdump', '-d', out / 'runtime.elf'))
        report.update(profile=profile,build=selected['build'],module_name=selected['module_name'],
            module_input_sha256=sha(module),module_sha256=sha(updated),runtime_bytes=len(runtime),
            runtime_payload_sha256=sha(runtime),kernel_unchanged=True,
            kernel_input_sha256=sha(kernel),timer_init_before_irq_publication=True,
            irq_and_sgi_acknowledgement_unchanged=True,short_reset_never_reloaded=True,
            linked_symbols={key:hex(value) for key,value in symbols.items() if key.startswith('ahv_trial_')})
        source_paths.extend((source/'trial_watchdog.c',source/'trial_watchdog.h',source/'trial_watchdog_irq.S'))
    report['sources']={str(p.relative_to(ROOT)):sha(p.read_bytes()) for p in source_paths}
    report['commands']=commands
    (out/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    return report


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--initializer',type=Path,required=True)
    parser.add_argument('--kernel',type=Path)
    parser.add_argument('--module',type=Path)
    parser.add_argument('--profile',choices=('m68ap','n45ap','iphone313'))
    parser.add_argument('--stall-before-xnu',action='store_true')
    parser.add_argument('--unattended-seconds',type=int)
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args()
    print(json.dumps(build(args.initializer,args.out,profile=args.profile,
        kernel_path=args.kernel,module_path=args.module,
        stall_before_xnu=args.stall_before_xnu,
        unattended_seconds=args.unattended_seconds),indent=2))
