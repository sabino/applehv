"""Synthetic checks for legacy Apple-tree phandle dependencies."""
import contextlib
import io
import json
import struct
import tempfile
import unittest
from pathlib import Path

from applehv.device_tree import (MAX_TREE_BYTES, AppleTreeNode,
                                  serialize_apple_tree)
from scripts.check_apple_tree_dependencies import check_file, inventory, main


def node(name, properties=(), children=()):
    return AppleTreeNode((('name', name.encode('ascii') + b'\0'), *properties),
                         tuple(children))


def u32(value):
    return struct.pack('<I', value)


class AppleTreeDependenciesTest(unittest.TestCase):
    def test_valid_interrupt_and_function_references_preserve_opaque_args(self):
        irq = node('interrupt-controller', (('AAPL,phandle', u32(0x100)),))
        power = node('power', (('AAPL,phandle', u32(0x200)),))
        client = node('client', (
            ('interrupt-parent', u32(0x100)),
            ('function-power-control', u32(0x200) + u32(7) + b'\x01\x02\x03'),
            ('vendor,opaque', b'not a reference'),
        ))
        report = inventory(node('device-tree', children=(irq, power, client)))

        self.assertTrue(report['structurally_valid'])
        self.assertEqual(report['hardware_support'], 'not_assessed')
        self.assertEqual(report['missing_targets'], [])
        self.assertEqual([item['phandle'] for item in report['handles']],
                         [0x100, 0x200])
        function = next(item for item in report['references']
                        if item['property'] == 'function-power-control')
        self.assertEqual(function['operation'], 7)
        self.assertEqual(function['arguments_hex'], '010203')
        self.assertEqual(function['node'], '/device-tree/client')

    def test_missing_power_target_is_reported(self):
        client = node('client', (('function-power-control',
                                  u32(0x404f20) + u32(3)),))
        report = inventory(node('device-tree', children=(client,)))

        self.assertFalse(report['structurally_valid'])
        self.assertEqual(report['missing_targets'][0]['phandle'], 0x404f20)
        self.assertEqual(report['missing_targets'][0]['node'],
                         '/device-tree/client')

    def test_malformed_and_truncated_reference_values_fail_closed(self):
        tree = node('device-tree', (
            ('AAPL,phandle', b'\x01\x00'),
            ('function-truncated', u32(0x100) + b'\x01\x02\x03'),
        ))
        report = inventory(tree)

        self.assertFalse(report['structurally_valid'])
        self.assertEqual({item['reason'] for item in report['malformed']}, {
            'expected_exactly_4_bytes', 'function_ref_shorter_than_8_bytes',
        })

    def test_duplicate_and_zero_handles_are_explicitly_invalid(self):
        first = node('first', (('AAPL,phandle', u32(0x42)),))
        second = node('second', (('AAPL,phandle', u32(0x42)),))
        zero = node('zero', (('AAPL,phandle', u32(0)),))
        client = node('client', (('interrupt-parent', u32(0)),))
        report = inventory(node('device-tree', children=(first, second, zero, client)))

        self.assertFalse(report['structurally_valid'])
        self.assertEqual(report['duplicate_handles'], [
            {'phandle': 0x42,
             'nodes': ['/device-tree/first', '/device-tree/second']},
        ])
        self.assertEqual({item['reason'] for item in report['malformed']}, {
            'zero_handle', 'zero_reference_handle',
        })

    def test_cli_emits_bounded_json_and_fails_for_dangling_reference(self):
        tree = serialize_apple_tree(node('device-tree', children=(
            node('client', (('interrupt-parent', u32(55)),)),
        )))
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'tree.bin'
            path.write_bytes(tree)
            result = check_file(path)
            self.assertEqual(result['tree_bytes'], len(tree))
            self.assertEqual(len(result['tree_sha256']), 64)
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                status = main(['--tree', str(path)])
            self.assertEqual(status, 1)
            self.assertFalse(json.loads(output.getvalue())['structurally_valid'])

    def test_paths_escape_separators_and_disambiguate_duplicate_names(self):
        first = node('cpu/path', (('AAPL,phandle', u32(1)),))
        second = node('cpu/path', (('AAPL,phandle', u32(2)),))
        literal_suffix = node('cpu/path!0', (('AAPL,phandle', u32(3)),))
        report = inventory(node('device-tree', children=(
            first, second, literal_suffix,
        )))

        paths = [item['node'] for item in report['handles']]
        self.assertEqual(paths, [
            '/device-tree/cpu%2Fpath!0',
            '/device-tree/cpu%2Fpath!1',
            '/device-tree/cpu%2Fpath%210',
        ])
        self.assertEqual(len(paths), len(set(paths)))

    def test_file_reader_rejects_tree_larger_than_parser_bound(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'oversized.bin'
            with path.open('wb') as handle:
                handle.truncate(MAX_TREE_BYTES + 1)
            with self.assertRaisesRegex(ValueError, 'size bound'):
                check_file(path)

    def test_inventory_rejects_unbounded_synthetic_tree(self):
        tree = node('device-tree', (('opaque', b'x' * MAX_TREE_BYTES),))
        with self.assertRaisesRegex(ValueError, 'size exceeds'):
            inventory(tree)


if __name__ == '__main__':
    unittest.main()
