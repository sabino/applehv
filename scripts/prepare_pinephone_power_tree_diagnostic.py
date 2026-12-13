#!/usr/bin/env python3
"""Make a private power-node isolation tree and matching boot arguments.

This is a bounded diagnostic only. It does not supply an A64/AXP803 driver or
create a bootable PinePhone image. Inputs and output must stay in ignored work/.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.device_tree import parse_apple_tree, remove_apple_subtree_bytes  # noqa: E402

WORK = ROOT / 'work'
POWER_PATH = ('device-tree', 'arm-io', 'power')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def prepare(tree, bootargs):
    root = parse_apple_tree(tree)
    if root.property('model') != b'iPod1,1\0' or not root.property(
            'compatible').startswith(b'N45AP\0'):
        raise ValueError('Expected the N45AP diagnostic tree')
    if len(bootargs) < 0x38 or struct.unpack_from('<I', bootargs, 0x34)[0] != len(tree):
        raise ValueError('Boot arguments do not describe the selected tree')
    arm_io = [node for node in root.children
              if node.property('name') == b'arm-io\0']
    if len(arm_io) != 1:
        raise ValueError('Expected one arm-io node')
    power = [node for node in arm_io[0].children
             if node.property('name') == b'power\0']
    if (len(power) != 1 or power[0].property('device_type') != b'power\0' or
            power[0].property('compatible') != b'power,s5l8900x\0'):
        raise ValueError('Expected one Samsung power controller node')
    derived = remove_apple_subtree_bytes(tree, POWER_PATH)
    args = bytearray(bootargs)
    struct.pack_into('<I', args, 0x34, len(derived))
    return derived, bytes(args)


def run(source_tree, expected_tree_sha256, source_bootargs,
        expected_bootargs_sha256, out):
    source_tree = source_tree.resolve(strict=True)
    source_bootargs = source_bootargs.resolve(strict=True)
    out = out.resolve()
    work = WORK.resolve()
    if (work not in source_tree.parents or work not in source_bootargs.parents or
            work not in out.parents):
        raise ValueError('All paths must be under ignored work/')
    tree, bootargs = source_tree.read_bytes(), source_bootargs.read_bytes()
    if sha256(tree) != expected_tree_sha256 or sha256(bootargs) != expected_bootargs_sha256:
        raise ValueError('An input hash differs from the selected input')
    derived, derived_args = prepare(tree, bootargs)
    out.mkdir(parents=True, exist_ok=False)
    with (out / 'device-tree-power-diagnostic.bin').open('xb') as handle:
        handle.write(derived)
    with (out / 'bootargs-power-diagnostic.bin').open('xb') as handle:
        handle.write(derived_args)
    result = {
        'schema_version': 1, 'diagnostic_only': True,
        'native_power_driver_present': False, 'complete_pinephone_tree': False,
        'source_tree_sha256': sha256(tree), 'derived_tree_sha256': sha256(derived),
        'source_bootargs_sha256': sha256(bootargs),
        'derived_bootargs_sha256': sha256(derived_args),
        'removed_path': '/'.join(POWER_PATH), 'removed_bytes': len(tree) - len(derived),
        'derived_tree_bytes': len(derived),
        'source_inputs_preserved': (sha256(source_tree.read_bytes()) == sha256(tree)
                                    and sha256(source_bootargs.read_bytes()) == sha256(bootargs))}
    (out / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-tree', type=Path, required=True)
    parser.add_argument('--expect-tree-sha256', required=True)
    parser.add_argument('--source-bootargs', type=Path, required=True)
    parser.add_argument('--expect-bootargs-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(run(args.source_tree, args.expect_tree_sha256,
                         args.source_bootargs, args.expect_bootargs_sha256,
                         args.out), indent=2))
