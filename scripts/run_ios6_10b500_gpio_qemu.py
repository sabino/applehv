#!/usr/bin/env python3
"""One bounded QEMU-only GPIO publication probe; no disk or network backend."""
import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv import ios6_10b500_gpio as gpio  # noqa: E402
from applehv import ios6_10b500_qemu as base  # noqa: E402


def build(out):
    out = Path(out).resolve()
    if (ROOT / 'work').resolve() not in out.parents:
        raise ValueError('Build outputs must remain below ignored work/')
    if shutil.disk_usage(ROOT).free <= base.FREE_SPACE_MINIMUM:
        raise ValueError('Less than 100 GB free')
    out.mkdir(parents=True, exist_ok=False)
    native = ROOT / 'platform/native'
    sources = [native / 'ios6-10b500-gpio' / name
               for name in ('entry.S', 'frontend.c', 'native.c')]
    sources.append(native / 'pinephone-xnu-input/a64_pio.c')
    hashes = {str(p.relative_to(ROOT)): base.sha256(p.read_bytes()) for p in
              [*sources, native / 'ios6-10b500-gpio/frontend.h',
               native / 'pinephone-xnu-input/a64_pio.h',
               ROOT / 'applehv/ios6_10b500_gpio.py', Path(__file__)]}
    receipt = {'schema_version': 1, 'source_sha256': hashes, 'commands': [],
               'physical_executed': False, 'storage_attached': False}

    def execute(argv):
        receipt['commands'].append(list(map(str, argv)))
        subprocess.run(argv, check=True, capture_output=True, text=True)

    try:
        tools = {name: shutil.which(name) for name in
                 ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy')}
        if not all(tools.values()):
            raise ValueError('clang/lld/llvm-nm/llvm-objcopy are required')
        linker = ''.join(f'{k} = {v:#x};\n' for k, v in gpio.BINDINGS.items()
                         if k not in ('xnu_lock', 'xnu_unlock'))
        linker += (f'SECTIONS {{ . = {gpio.CODE_VIRTUAL:#x};\n'
                   '.text : SUBALIGN(4) { KEEP(*(.text.gpio_entry)) *(.text*) *(.rodata*) }\n'
                   '. = ALIGN(4); gpio_text_end = .;\n'
                   f'. = {gpio.DATA_VIRTUAL:#x};\n'
                   '.data : { *(.data*) }\n.bss : { *(.bss*) *(COMMON) }\n'
                   '. = ALIGN(4); gpio_data_end = .;\n'
                   '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) } }\n'
                   f'ASSERT(gpio_text_end <= {gpio.CODE_VIRTUAL + gpio.CODE_BYTES:#x}, '
                   '"GPIO original method footprint overflow")\n'
                   f'ASSERT(gpio_data_end <= {base.MODULE_VIRTUAL + base.MODULE_BYTES:#x}, '
                   '"GPIO data overflow")\n')
        (out / 'gpio.ld').write_text(linker)
        objects = []
        for source in sources:
            obj = out / (source.name + '.o')
            objects.append(obj)
            execute([tools['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-mthumb',
                     '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                     '-fno-pic', '-ffunction-sections', '-fdata-sections', '-flto',
                     '-Oz', '-Wall', '-Wextra', '-Werror', '-I',
                     str(native / 'pinephone-xnu-input'), '-c', str(source), '-o', str(obj)])
        execute([tools['ld.lld'], '--gc-sections', '-T', str(out / 'gpio.ld'),
                 '-Map', str(out / 'gpio.map'), '-o', str(out / 'gpio.elf'),
                 *map(str, objects)])
        undefined = subprocess.check_output([tools['llvm-nm'], '-u', out / 'gpio.elf'], text=True)
        if undefined.strip():
            raise ValueError('Unresolved GPIO adapter symbols')
        symbols = {w[2]: int(w[0], 16) for line in subprocess.check_output(
            [tools['llvm-nm'], out / 'gpio.elf'], text=True).splitlines()
                   if len(w := line.split()) == 3}
        for name in ('xnu_lock', 'xnu_unlock'):
            if symbols.get(name) != gpio.BINDINGS[name]:
                raise ValueError('Incorrect exact-build ARM mutex binding')
        execute([tools['llvm-objcopy'], '-O', 'binary', str(out / 'gpio.elf'),
                 str(out / 'gpio.raw')])
        code = (out / 'gpio.raw').read_bytes()
        receipt.update(symbols={k: hex(v) for k, v in symbols.items()},
                       code_bytes=len(code), code_sha256=base.sha256(code),
                       elf_sha256=base.sha256((out / 'gpio.elf').read_bytes()))
        return code, symbols, receipt
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        receipt.update(error=str(error), tool_stderr=getattr(error, 'stderr', None))
        raise
    finally:
        (out / 'build-receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')


def run(qemu, kernel, tree, dtb, out, timeout=20):
    out = Path(out).resolve()
    code, symbols, receipt = build(out.with_name(out.name + '-build'))
    spec = importlib.util.spec_from_file_location(
        '_ios6_gpio_base_runner', ROOT / 'scripts/run_ios6_10b500_qemu.py')
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    original = base.timer_adapter

    def compose(staged, timer_symbols, timer_code):
        result, changes = original(staged, timer_symbols, timer_code)
        result, gpio_changes = gpio.stage_adapter(result, symbols, code)
        return result, changes + gpio_changes

    # Local synchronous process scope: accepted tooling/files are unchanged.
    base.timer_adapter = compose
    try:
        report = runner.run(qemu, kernel, tree, dtb, out, timeout, phase='timer')
    finally:
        base.timer_adapter = original
    report.update(gpio_build=receipt, gpio_symbols={k: hex(v) for k, v in symbols.items()},
                  legacy_client_map=[], hardware_eint_supported=False,
                  stock_restart_exercised=False, readonly_root_attached=False)
    uart_path = out / 'uart0.txt'
    uart = uart_path.read_text(errors='replace') if uart_path.exists() else ''
    report['gpio_native_pio_verified'] = 'AHV GPIO native PIO verified' in uart
    report['gpio_named_controller_published'] = 'AHV GPIO named controller published' in uart
    report['gpio_absent_function_lines'] = [line for line in uart.splitlines()
                                           if 'AHV GPIO absent function' in line]
    (out / 'gpio-report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('qemu', 'kernel', 'tree', 'dtb', 'out'):
        parser.add_argument('--' + name, type=Path, required=name == 'out')
    parser.add_argument('--timeout', type=float, default=20)
    parser.add_argument('--build-only', action='store_true')
    args = parser.parse_args()
    if args.build_only:
        _, _, result = build(args.out)
    else:
        if not all((args.qemu, args.kernel, args.tree, args.dtb)):
            parser.error('qemu/kernel/tree/dtb are required for execution')
        result = run(args.qemu, args.kernel, args.tree, args.dtb, args.out, args.timeout)
    print(json.dumps(result, indent=2))
