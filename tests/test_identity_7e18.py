"""Private profile identity guards and unrelated-byte preservation."""
import hashlib
import struct
import unittest

from applehv.device_tree import (AppleTreeNode, add_apple_child_bytes, parse_apple_tree,
                                replace_apple_property_bytes, serialize_apple_tree)
from applehv.identity_7e18 import (IDENTITY_NODES, KERNEL_SHA256, SERIAL_BYTES,
                                 SYNTHETIC_BLUETOOTH_MAC, SYNTHETIC_SERIAL,
                                 SYNTHETIC_UDID, SYNTHETIC_WIFI_MAC,
                                 prepare_7e18_identity_tree)


class Identity7E18Tests(unittest.TestCase):
    def fixture(self, *, serial=bytes(32), model=b'iPhone1,1\0',
                compatible=b'M68AP\0iPhone1,1\0AppleARM\0', name=b'device-tree\0', children=()):
        child = AppleTreeNode((('name', b'unrelated\0'), ('evidence', b'XYZ')), ())
        data = bytearray(serialize_apple_tree(AppleTreeNode((('name', name),
            ('model', model), ('compatible', compatible), ('serial-number', serial),
            ('mlb-serial-number', bytes(32))), (child, *children))))
        # Retain noncanonical padding; a whole-tree reserialization would lose it.
        index = data.index(b'XYZ')
        data[index + 3] = 0xA5
        return bytes(data)

    def prepare(self, data, **overrides):
        args = dict(kernel_sha256=KERNEL_SHA256, build='7E18',
                    source_sha256=hashlib.sha256(data).hexdigest())
        args.update(overrides)
        return prepare_7e18_identity_tree(data, **args)

    def test_exact_synthetic_inputs_and_expected_digest(self):
        self.assertEqual(SYNTHETIC_SERIAL, 'SYN00001AHV-PINE0001')
        self.assertEqual(len(SERIAL_BYTES), 32)
        self.assertEqual(SERIAL_BYTES, b'SYN00001AHV-PINE0001' + bytes(12))
        self.assertEqual(SYNTHETIC_WIFI_MAC, b'\x02PINE\x01')
        self.assertEqual(SYNTHETIC_BLUETOOTH_MAC, b'\x02PINE\x02')
        self.assertTrue(all(mac[0] & 3 == 2 for mac in (SYNTHETIC_WIFI_MAC, SYNTHETIC_BLUETOOTH_MAC)))
        self.assertEqual(SYNTHETIC_UDID, hashlib.sha1(
            b'SYN00001AHV-PINE000102:50:49:4e:45:0102:50:49:4e:45:02').hexdigest())

    def test_only_serial_root_count_and_appended_nubs_change(self):
        data = self.fixture()
        original = bytes(data)
        result = self.prepare(data)
        expected = bytearray(data)
        marker = b'serial-number'.ljust(32, b'\0') + struct.pack('<I', 32)
        start = data.index(marker) + len(marker)
        expected[start:start + 32] = SERIAL_BYTES
        struct.pack_into('<I', expected, 4, 3)
        expected.extend(b''.join(serialize_apple_tree(node) for node in IDENTITY_NODES))
        self.assertEqual(result, bytes(expected))
        self.assertEqual(data, original)
        root = parse_apple_tree(result)
        self.assertEqual(root.property('serial-number'), SERIAL_BYTES)
        self.assertEqual(root.property('mlb-serial-number'), bytes(32))
        self.assertEqual(root.children[-2:], IDENTITY_NODES)
        self.assertIn(b'XYZ\xa5', result)
        self.assertTrue(all(len(node.properties) == 2 and not node.children for node in IDENTITY_NODES))

    def test_completed_preparation_is_byte_identical(self):
        result = self.prepare(self.fixture())
        self.assertIs(self.prepare(result), result)

    def test_kernel_build_and_source_guards(self):
        data = self.fixture()
        for args in ({'kernel_sha256': '0' * 64}, {'kernel_sha256': KERNEL_SHA256.upper()},
                     {'build': '4A102'}, {'build': '7e18'}, {'source_sha256': '0' * 64},
                     {'source_sha256': None}):
            with self.subTest(args=args), self.assertRaises(ValueError):
                self.prepare(data, **args)

    def test_wrong_model_and_compatible(self):
        for args in ({'model': b'iPod1,1\0'}, {'name': b'other\0'},
                     {'compatible': b'N45AP\0iPod1,1\0AppleARM\0'},
                     {'compatible': b'M68AP\0iPhone1,1\0AppleARM\0extra\0'}):
            with self.subTest(args=args), self.assertRaises(ValueError):
                self.prepare(self.fixture(**args))

    def test_serial_width_or_foreign_value(self):
        for serial in (bytes(31), bytes(33), b'X' + bytes(31), b'ACTUAL'.ljust(32, b'\0')):
            with self.subTest(serial=serial), self.assertRaises(ValueError):
                self.prepare(self.fixture(serial=serial))

    def test_rejects_partial_preparation(self):
        for data in (self.fixture(serial=SERIAL_BYTES),
                     self.fixture(children=(IDENTITY_NODES[0],)),
                     self.fixture(children=IDENTITY_NODES),
                     self.fixture(serial=SERIAL_BYTES, children=(IDENTITY_NODES[0],))):
            with self.subTest(data=data), self.assertRaises(ValueError):
                self.prepare(data)

    def test_conflicting_mac_or_hardware_properties(self):
        for properties in (
                (('name', b'sdio\0'), ('local-mac-address', bytes(6))),
                (('name', b'bluetooth\0'), ('local-mac-address', SYNTHETIC_BLUETOOTH_MAC), ('reg', bytes(8))),
                (('name', b'sdio\0'), ('compatible', b'sdio,s5l8900x\0')),
                (('name', b'sdio@0\0'), ('local-mac-address', SYNTHETIC_WIFI_MAC))):
            with self.subTest(properties=properties), self.assertRaises(ValueError):
                self.prepare(self.fixture(children=(AppleTreeNode(properties, ()),)))

    def test_same_name_compatible_on_other_node_is_conflict(self):
        for key in ('compatible', 'device_type', 'model'):
            node = AppleTreeNode((('name', b'other\0'), (key, b'bluetooth\0')), ())
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.prepare(self.fixture(children=(node,)))

    def test_nested_identity_does_not_claim_root_publication(self):
        nested = AppleTreeNode((('name', b'arm-io\0'),), (IDENTITY_NODES[0],))
        with self.assertRaises(ValueError):
            self.prepare(self.fixture(children=(nested,)))

    def test_duplicate_exact_nodes_are_rejected(self):
        with self.assertRaises(ValueError):
            self.prepare(self.fixture(serial=SERIAL_BYTES,
                children=(IDENTITY_NODES[0], IDENTITY_NODES[0], IDENTITY_NODES[1])))

    def test_ambiguous_or_missing_guard_properties(self):
        root = parse_apple_tree(self.fixture())
        for properties in (root.properties + (('serial-number', bytes(32)),),
                           tuple((k, v) for k, v in root.properties if k != 'model')):
            with self.subTest(properties=properties), self.assertRaises(ValueError):
                self.prepare(serialize_apple_tree(AppleTreeNode(properties, root.children)))

    def test_truncated_or_nonbytes_input_rejected(self):
        for data in (self.fixture()[:-1], bytes(), bytearray(self.fixture())):
            with self.subTest(data=data), self.assertRaises(ValueError):
                self.prepare(data)


if __name__ == '__main__':
    unittest.main()
