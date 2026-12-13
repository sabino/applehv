"""Original synthetic vtable checks; no Apple binary in the test suite."""
import copy
import json
import struct
import unittest

from scripts.verify_private_block_device_vtable import (
    BUILD_SPECS, SPEC, mapped_bytes, select_spec, validate)


def fixture(build='4A102'):
    spec = copy.deepcopy(json.loads(BUILD_SPECS[build].read_text()))
    spec['vtable_address'] = '0x100'
    spec['meta_table_address'] = '0x700'
    data = bytearray(0x900)
    for slot in spec['slots']:
        struct.pack_into('<I', data, 0x100 + int(slot['offset'], 16),
                         int(slot['target_thumb'], 16))
    for slot in spec.get('common_slots', []):
        base = 0x100 if slot['table'] == 'object' else 0x700
        struct.pack_into('<I', data, base + int(slot['offset'], 16),
                         int(slot['target_thumb'], 16))
    commands = [{'command': 1, 'vmaddr': 0, 'fileoff': 0,
                 'filesize': len(data)}]
    return data, commands, spec


class PrivateBlockDeviceVtableTest(unittest.TestCase):
    def test_build_selection_rejects_unknown_or_mismatched_kernel(self):
        for build, path in BUILD_SPECS.items():
            expected = json.loads(path.read_text())['binary_sha256']
            self.assertEqual(select_spec(expected)[0], path)
            self.assertEqual(select_spec(expected, build)[0], path)
        old_hash = json.loads(SPEC.read_text())['binary_sha256']
        for digest, build in [('0' * 64, None), (old_hash, '7E18'),
                              (old_hash, 'future')]:
            with self.assertRaises(ValueError):
                select_spec(digest, build)

    def test_new_table_checks_added_methods_and_common_object_slots(self):
        data, commands, spec = fixture('7E18')
        slots = validate(data, commands, spec)
        self.assertEqual(len(slots), 27)
        self.assertEqual(sum(s['kind'] == 'pure_virtual' for s in slots), 17)
        self.assertEqual(slots[-3]['method'], 'doAsyncReadWriteWithAttributes')
        for address in (0x100 + 0x3ac, 0x100 + 0x1c, 0x700 + 0x44):
            broken = bytearray(data)
            struct.pack_into('<I', broken, address, 0)
            with self.assertRaisesRegex(ValueError, 'mismatch'):
                validate(broken, commands, spec)
        truncated = bytearray(data[:0x100 + 0x3ac])
        with self.assertRaises(ValueError):
            validate(truncated, commands, spec)

    def test_all_required_slots_match_and_one_changed_target_fails(self):
        data, commands, spec = fixture()
        slots = validate(data, commands, spec)
        self.assertEqual(len(slots), 24)
        self.assertEqual(len([s for s in slots if s['kind'] == 'pure_virtual']), 19)
        self.assertEqual(slots[11]['method'], 'reportBlockSize')
        self.assertEqual(slots[11]['offset'], '0x378')
        struct.pack_into('<I', data, 0x100 + 0x378, 0xc012646f)
        with self.assertRaisesRegex(ValueError, '0x378'):
            validate(data, commands, spec)

    def test_file_mapping_rejects_ambiguous_or_missing_spans(self):
        data, commands, _ = fixture()
        self.assertEqual(mapped_bytes(data, commands, 0x100, 4), bytes(data[0x100:0x104]))
        with self.assertRaises(ValueError):
            mapped_bytes(data, commands * 2, 0x100, 4)
        with self.assertRaises(ValueError):
            mapped_bytes(data, commands, len(data) - 2, 4)


if __name__ == '__main__':
    unittest.main()
