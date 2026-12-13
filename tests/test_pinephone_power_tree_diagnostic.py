"""Synthetic private power-node diagnostic checks."""
import hashlib
import struct
import tempfile
import unittest
from pathlib import Path

from applehv.device_tree import AppleTreeNode, parse_apple_tree, serialize_apple_tree
from scripts.prepare_pinephone_power_tree_diagnostic import WORK, prepare, run


def fixture():
    power = AppleTreeNode((('name', b'power\0'), ('device_type', b'power\0'),
                           ('compatible', b'power,s5l8900x\0')), ())
    keep = AppleTreeNode((('name', b'uart0\0'),), ())
    arm_io = AppleTreeNode((('name', b'arm-io\0'),), (power, keep))
    root = AppleTreeNode((('name', b'device-tree\0'), ('model', b'iPod1,1\0'),
                          ('compatible', b'N45AP\0')), (arm_io,))
    tree = serialize_apple_tree(root)
    bootargs = bytearray(0x40)
    struct.pack_into('<I', bootargs, 0x34, len(tree))
    return tree, bytes(bootargs)


class PinephonePowerTreeDiagnosticTest(unittest.TestCase):
    def test_prepare_removes_only_power_and_updates_length(self):
        tree, args = fixture()
        derived, derived_args = prepare(tree, args)
        arm_io = parse_apple_tree(derived).children[0]
        self.assertEqual([child.property('name') for child in arm_io.children],
                         [b'uart0\0'])
        self.assertEqual(struct.unpack_from('<I', derived_args, 0x34)[0], len(derived))
        self.assertEqual(derived_args[:0x34], args[:0x34])
        self.assertEqual(derived_args[0x38:], args[0x38:])
        self.assertEqual(parse_apple_tree(tree).children[0].children[0]
                         .property('name'), b'power\0')
        with self.assertRaises(ValueError):
            prepare(tree, bytes(0x40))

    def test_runner_hashes_inputs_and_refuses_overwrite(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temp:
            root = Path(temp)
            tree, args = fixture()
            source_tree, source_args, out = (root / 'tree.bin', root / 'args.bin',
                                             root / 'out')
            source_tree.write_bytes(tree)
            source_args.write_bytes(args)
            tree_hash = hashlib.sha256(tree).hexdigest()
            args_hash = hashlib.sha256(args).hexdigest()
            report = run(source_tree, tree_hash, source_args, args_hash, out)
            self.assertTrue(report['diagnostic_only'])
            self.assertTrue(report['source_inputs_preserved'])
            self.assertFalse(report['native_power_driver_present'])
            with self.assertRaises(FileExistsError):
                run(source_tree, tree_hash, source_args, args_hash, out)
            with self.assertRaises(ValueError):
                run(source_tree, '0' * 64, source_args, args_hash, root / 'bad')


if __name__ == '__main__':
    unittest.main()
