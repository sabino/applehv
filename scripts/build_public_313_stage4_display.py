"""Build the 7E18 Stage 4 display parent from checked local inputs."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.device_tree import (
    AppleTreeNode, add_apple_child_bytes, parse_apple_tree,
    add_apple_property_bytes,
)
from applehv.display_bindings import (
    METHOD_EXPORTS, validate_display_bindings, verify_display_method_slots,
)
from applehv.native_bindings import select_bindings
from scripts.build_pinephone_xnu_display import build

KERNEL_SHA = 'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9'


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--stock-tree', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--parent', choices=('arm-io', 'root', 'arm-io-stock'), default='arm-io')
    args = parser.parse_args()
    out, base, stock_tree = (path.resolve() for path in
                             (args.out, args.base, args.stock_tree))
    work_root = (ROOT / 'work').resolve()
    if not all(path.is_relative_to(work_root) for path in (out, base, stock_tree)):
        parser.error('all inputs and output must be beneath ignored work/')
    if out.exists():
        parser.error('output directory already exists')
    if sha(stock_tree) != 'e7d96f79f886a71cf92b3eefa57a666edd3da955e767ee1ade68310343717aaf':
        parser.error('stock 7E18 device tree hash differs')
    profile = select_bindings(KERNEL_SHA, '7E18')
    binding = validate_display_bindings(profile)
    base_report = json.loads((base / 'build-report.json').read_text())
    before = {name: sha(base / name) for name in base_report['files']}
    assert before == base_report['files']
    assert before['kernel.bin'] == 'a76e5de5a61fad2b92a989d2c3cff2f92b0c2493bfb594a285a5098e28bef0fa'
    out.mkdir()
    report = build(out / 'display-build', KERNEL_SHA, '7E18')
    assert report['passed'], report
    for name in before:
        shutil.copyfile(base / name, out / name)
    commands = []

    def run(argv):
        argv = list(map(str, argv))
        commands.append(argv)
        return subprocess.check_output(argv, text=True, stderr=subprocess.STDOUT)

    # The accepted module occupies 0x0000..0x1308 and 0x8000..0x80fc.
    # The complete remaining slot is already reserved by the guest bootargs.
    linker = out / 'display.ld'
    linker.write_text('''SECTIONS {
      . = 0xc0809000;
      .text : { *(.text*) }
      .rodata : { *(.rodata*) }
      .data : { *(.data*) }
      .bss : { *(.bss*) *(COMMON) }
      . = ALIGN(4);
      display_end = .;
      .end : { BYTE(0) }
      /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }
    }''')
    elf = out / 'display.elf'
    run(['ld.lld', '-T', linker, '--entry=native_display_start',
         out / 'display-build/display-service.o', '-o', elf])
    assert not run(['llvm-nm', '-u', elf]).strip()
    symbols = {w[2]: int(w[0], 16)
               for line in run(['llvm-nm', '-an', elf]).splitlines()
               if len(w := line.split()) == 3}
    (out / 'display-disassembly.txt').write_text(run(['llvm-objdump', '-d', elf]))
    run(['llvm-objcopy', '-O', 'binary', elf, out / 'display.raw'])
    raw = (out / 'display.raw').read_bytes()
    assert len(raw) <= 0x7000 and symbols['display_end'] < 0xc0810000
    module = bytearray((out / 'module.bin').read_bytes())
    assert len(module) == 0x10000 and not any(module[0x9000:])
    module[0x9000:0x9000 + len(raw)] = raw
    assert module[:0x9000] == (base / 'module.bin').read_bytes()[:0x9000]
    (out / 'module.bin').write_bytes(module)
    kernel = bytearray((out / 'kernel.bin').read_bytes())
    verify_display_method_slots(profile, lambda address:
        struct.unpack_from('<I', kernel, address - 0xc0000000)[0])
    table = int(binding['symbols']['display_vtable']['address'], 16)
    changes = []
    for name, method in binding['methods'].items():
        address = table + method['slot']
        old = int(method['original']['address'], 16)
        assert struct.unpack_from('<I', kernel, address - 0xc0000000)[0] == old
        target = symbols[METHOD_EXPORTS[name]] | 1
        struct.pack_into('<I', kernel, address - 0xc0000000, target)
        changes.append({'method': name, 'address': hex(address),
                        'before': hex(old), 'after': hex(target)})
    (out / 'kernel.bin').write_bytes(kernel)
    stock = parse_apple_tree(stock_tree.read_bytes())
    arm_io = next(n for n in stock.children if n.property('name') == b'arm-io\0')
    clcd = next(n for n in arm_io.children if n.property('name') == b'clcd\0')
    # Native start/setup never touch Samsung LCD MMIO or register its IRQ.
    clcd = AppleTreeNode(tuple((k, v) for k, v in clcd.properties
                               if k not in ('interrupt-parent', 'interrupts')), ())
    parent = ('device-tree',) if args.parent == 'root' else ('device-tree', 'arm-io')
    tree = add_apple_child_bytes((out / 'device-tree.bin').read_bytes(), parent, clcd)
    if args.parent == 'arm-io-stock':
        tree = add_apple_property_bytes(tree, parent, 'compatible', arm_io.property('compatible'))
        tree = add_apple_property_bytes(tree, parent, 'no-clock-gate', b'')
        tree = add_apple_property_bytes(tree, parent, 'no-power-gate', b'')
    (out / 'device-tree.bin').write_bytes(tree)
    bootargs = bytearray((out / 'bootargs.bin').read_bytes())
    assert struct.unpack_from('<I', bootargs, 0x10)[0] == 0x50840000
    struct.pack_into('<I', bootargs, 0x34, len(tree))
    (out / 'bootargs.bin').write_bytes(bootargs)
    assert before == {name: sha(base / name) for name in before}
    result = dict(base_report)
    result.update(parent=str(base), display_kernel_sha256=KERNEL_SHA,
                  stock_tree_sha256=sha(stock_tree),
                  display_code_pa='0x50809000', display_code_va='0xc0809000',
                  display_slot_bytes=0x7000, display_payload_bytes=len(raw),
                  display_vtable_guards=changes, display_node_parent=list(parent),
                  display_build_report_sha256=sha(out / 'display-build/report.json'),
                  display_symbols={k: hex(v) for k, v in symbols.items()
                                   if k.startswith(('native_display_', 'display_end'))},
                  files={name: sha(out / name) for name in before},
                  commands=commands, original_inputs_unchanged=True,
                  physical_executed=False, security_code_or_policy_changed=False,
                  note='No renderer environment selection yet; first verify stock framebuffer publication.')
    (out / 'build-report.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps({k: result[k] for k in (
        'display_payload_bytes', 'display_slot_bytes', 'display_node_parent',
        'original_inputs_unchanged', 'physical_executed')}, indent=2))


if __name__ == '__main__':
    main()
