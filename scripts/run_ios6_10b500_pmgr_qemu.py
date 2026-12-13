#!/usr/bin/env python3
"""Bounded diskless QEMU-only partial PMGR provider behind unchanged GPIO/timer."""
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
from applehv import ios6_10b500_pmgr as pmgr  # noqa: E402
from applehv import ios6_10b500_qemu as base  # noqa: E402


def build(out):
    out = Path(out).resolve()
    if (ROOT / 'work').resolve() not in out.parents:
        raise ValueError('Build outputs must remain under ignored work/')
    if shutil.disk_usage(ROOT).free <= base.FREE_SPACE_MINIMUM:
        raise ValueError('Less than 100 GB free')
    out.mkdir(parents=True, exist_ok=False)
    native = ROOT / 'platform/native/ios6-10b500-pmgr'
    sources = [native / name for name in ('entry.S', 'frontend.c', 'native.c')]
    receipt = {'schema_version': 1, 'source_sha256': {
        str(p.relative_to(ROOT)): base.sha256(p.read_bytes()) for p in
        [*sources, native / 'frontend.h', ROOT / 'applehv/ios6_10b500_pmgr.py',
         Path(__file__)]}, 'commands': [], 'physical_executed': False,
        'storage_attached': False, 'hardware_management_admitted': []}

    def execute(argv):
        receipt['commands'].append(list(map(str, argv)))
        subprocess.run(argv, check=True, capture_output=True, text=True)

    try:
        tools = {name: shutil.which(name) for name in
                 ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy')}
        if not all(tools.values()):
            raise ValueError('clang/lld/llvm-nm/llvm-objcopy are required')
        linker = ''.join(f'{k} = {v:#x};\n' for k, v in pmgr.BINDINGS.items())
        linker += (f'SECTIONS {{ . = {pmgr.CODE_VIRTUAL:#x};\n'
                   '.text : SUBALIGN(4) { KEEP(*(.text.pmgr_entry)) *(.text*) *(.rodata*) }\n'
                   '. = ALIGN(4); pmgr_text_end = .;\n'
                   f'. = {pmgr.DATA_VIRTUAL:#x};\n'
                   '.data : { *(.data*) }\n.bss : { *(.bss*) *(COMMON) }\n'
                   '. = ALIGN(4); pmgr_data_end = .;\n'
                   '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) } }\n'
                   f'ASSERT(pmgr_text_end <= {pmgr.CODE_VIRTUAL + pmgr.CODE_BYTES:#x}, '
                   '"PMGR executable footprint overflow")\n'
                   f'ASSERT(pmgr_data_end <= {base.MODULE_VIRTUAL + base.MODULE_BYTES:#x}, '
                   '"PMGR data reserve overflow")\n')
        (out / 'pmgr.ld').write_text(linker)
        objects = []
        for source in sources:
            obj = out / (source.name + '.o')
            objects.append(obj)
            execute([tools['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-mthumb',
                     '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                     '-fno-pic', '-ffunction-sections', '-fdata-sections', '-flto',
                     '-Oz', '-Wall', '-Wextra', '-Werror', '-c', str(source), '-o', str(obj)])
        execute([tools['ld.lld'], '--gc-sections', '-T', str(out / 'pmgr.ld'),
                 '-Map', str(out / 'pmgr.map'), '-o', str(out / 'pmgr.elf'),
                 *map(str, objects)])
        undefined = subprocess.check_output([tools['llvm-nm'], '-u', out / 'pmgr.elf'], text=True)
        if undefined.strip():
            raise ValueError('Unresolved PMGR symbols')
        symbol_text = subprocess.check_output([tools['llvm-nm'], out / 'pmgr.elf'], text=True)
        symbols = {w[2]: int(w[0], 16) for line in symbol_text.splitlines()
                   if len(w := line.split()) == 3}
        for name in pmgr.NATIVE_FUNCTIONS:
            if not pmgr.CODE_VIRTUAL <= (symbols.get(name, 0) & ~1) < symbols['pmgr_text_end']:
                raise ValueError('Missing or unbounded PMGR method: ' + name)
        if symbols.get('ctx') != pmgr.DATA_VIRTUAL:
            raise ValueError('Incorrect PMGR context placement')
        execute([tools['llvm-objcopy'], '-O', 'binary', str(out / 'pmgr.elf'),
                 str(out / 'pmgr.raw')])
        code = (out / 'pmgr.raw').read_bytes()
        if len(code) > pmgr.CODE_BYTES:
            raise ValueError('PMGR raw output overflow')
        receipt.update(symbols={k: hex(v) for k, v in symbols.items()},
                       code_bytes=len(code), code_sha256=base.sha256(code),
                       elf_sha256=base.sha256((out / 'pmgr.elf').read_bytes()))
        return code, symbols, receipt
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        receipt.update(error=str(error), tool_stderr=getattr(error, 'stderr', None))
        raise
    finally:
        (out / 'build-receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')


def run(qemu, kernel, tree, dtb, out, timeout=20):
    if not 0 < timeout <= 60:
        raise ValueError('PMGR trial must be bounded to at most 60 seconds')
    out = Path(out).resolve()
    code, symbols, receipt = build(out.with_name(out.name + '-pmgr-build'))
    spec = importlib.util.spec_from_file_location(
        '_ios6_pmgr_gpio_runner', ROOT / 'scripts/run_ios6_10b500_gpio_qemu.py')
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    original = gpio.stage_adapter

    def compose(staged, gpio_symbols, gpio_code):
        result, changes = original(staged, gpio_symbols, gpio_code)
        result, pmgr_changes = pmgr.stage_adapter(result, symbols, code)
        return result, changes + pmgr_changes

    # Only this synchronous isolated process's composition changes. Accepted
    # runner/source files and GPIO/timer contracts remain unmodified.
    gpio.stage_adapter = compose
    try:
        report = runner.run(qemu, kernel, tree, dtb, out, timeout)
    finally:
        gpio.stage_adapter = original
    uart = (out / 'uart0.txt').read_text(errors='replace')
    report.update(pmgr_build=receipt, pmgr_symbols={k: hex(v) for k, v in symbols.items()},
                  pmgr_partial_provider_published='AHV PMGR partial CPU policy published' in uart,
                  pmgr_function_lines=[line for line in uart.splitlines() if 'AHV PMGR function' in line],
                  pmgr_setup_lines=[line for line in uart.splitlines() if 'AHV PMGR CPU setup' in line],
                  hardware_management_admitted=[], clock_rates_supplied=False,
                  extra_wfi_added=False, pmgr_runtime_wfi_wake_proven=False,
                  stock_restart_exercised=False, readonly_root_attached=False)
    (out / 'pmgr-report.json').write_text(json.dumps(report, indent=2) + '\n')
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
