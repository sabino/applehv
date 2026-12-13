"""Synthetic checks for the private, byte-preserving N45AP tree diagnostic."""
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest

from applehv.device_tree import AppleTreeNode, parse_apple_tree, serialize_apple_tree
from scripts.prepare_pinephone_apple_tree_diagnostic import (WORK, prepare_tree,
                                                              run)


def tree_fixture():
    cpu = AppleTreeNode((('name', b'cpu0\0'), ('device_type', b'cpu\0'),
                         ('timebase-frequency', struct.pack('<I', 6000000))), ())
    cpus = AppleTreeNode((('name', b'cpus\0'),), (cpu,))
    uart = AppleTreeNode((('name', b'uart0\0'), ('device_type', b'uart\0'),
                          ('reg', struct.pack('<II', 0x04c00000, 0x1000))), ())
    arm_io = AppleTreeNode((('name', b'arm-io\0'),
                            ('device_type', b's5l8900x-io\0'),
                            ('ranges', struct.pack('<6I', 0, 0x38000000,
                                                   0x08000000, 0x10000000,
                                                   0x18000000, 0x10000000))), (uart,))
    root = AppleTreeNode((('name', b'device-tree\0'),
                          ('model', b'iPod1,1\0'),
                          ('compatible', b'N45AP\0iPod1,1\0AppleARM\0')),
                         (cpus, arm_io))
    return serialize_apple_tree(root)


SERIAL = ('APPLEHV_PINEPHONE_A32_IRQ_PROBE v3\n'
          'CPSR=0x000001d3\nFDT=0x44000000\n'
          'MMU_SCTLR=0x00c50839\nMMIO_DESCRIPTOR=0x01c10416\n'
          'GICD_TYPER=0x00000008\nCNTFRQ=0x03b9aca0\n'
          'TIMEBASE_START=0x00000000:0x00000100\n'
          'TIMEBASE_END=0x00000000:0x00001000\nA32_TIMEBASE_PASS\n'
          'TIMEBASE_IRQ=0x00000000:0x00141000\n'
          'IRQ_ID=0x0000001e\nA32_TIMER_IRQ_PASS\n')


class PinephoneAppleTreeDiagnosticTest(unittest.TestCase):
    def test_changes_only_selected_scalars_and_preserves_input(self):
        original = tree_fixture()
        derived = prepare_tree(original, 62500000)
        self.assertEqual(len(original), len(derived))
        self.assertLessEqual(sum(a != b for a, b in zip(original, derived)), 12)
        self.assertNotEqual(original, derived)
        self.assertEqual(parse_apple_tree(original).children[0].children[0]
                         .property_u32('timebase-frequency'), 6000000)
        self.assertEqual(parse_apple_tree(derived).children[0].children[0]
                         .property_u32('timebase-frequency'), 62500000)
        self.assertEqual(parse_apple_tree(derived).children[1].children[0]
                         .property('reg'), struct.pack('<II', 0x28000, 0x1000))
        with self.assertRaises(ValueError):
            prepare_tree(original.replace(b'iPod1,1\0', b'iPad1,1\0', 1),
                         62500000)

    def test_runner_requires_measured_clock_and_refuses_overwrite(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temp:
            base = Path(temp)
            source, timer, out = base / 'source.bin', base / 'timer.json', base / 'out'
            original = tree_fixture()
            source.write_bytes(original)
            timer.write_text(json.dumps({'passed': True, 'serial': SERIAL}))
            expected = hashlib.sha256(original).hexdigest()
            report = run(source, expected, timer, out)
            self.assertTrue(report['diagnostic_only'])
            self.assertFalse(report['complete_pinephone_tree'])
            self.assertEqual(source.read_bytes(), original)
            self.assertEqual(hashlib.sha256((out / 'device-tree-diagnostic.bin')
                                            .read_bytes()).hexdigest(),
                             report['derived_tree_sha256'])
            with self.assertRaises(FileExistsError):
                run(source, expected, timer, out)
            timer.write_text(json.dumps({'passed': False, 'serial': SERIAL}))
            with self.assertRaises(ValueError):
                run(source, expected, timer, base / 'bad-timer')
            with self.assertRaises(ValueError):
                run(source, '0' * 64, timer, base / 'bad-hash')


if __name__ == '__main__':
    unittest.main()
