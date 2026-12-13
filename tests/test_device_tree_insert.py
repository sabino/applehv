"""Raw Apple device-tree insertion checks with noncanonical input padding."""
import struct
import unittest

from applehv.device_tree import (AppleTreeNode, MAX_TREE_BYTES,
                                  add_apple_child_bytes,
                                  add_apple_property_bytes, parse_apple_tree,
                                  remove_apple_property_bytes,
                                  remove_apple_subtree_bytes,
                                  serialize_apple_tree)


def property_record(name, value, name_fill=b'\0', value_fill=b'\0'):
    encoded = name.encode('ascii')
    field = encoded + b'\0' + name_fill * (31 - len(encoded))
    return (field + struct.pack('<I', len(value)) + value +
            value_fill * (-len(value) % 4))


def node(records, children=()):
    return (struct.pack('<II', len(records), len(children)) +
            b''.join(records) + b''.join(children))


class AppleTreeInsertTest(unittest.TestCase):
    def test_child_insert_preserves_noncanonical_siblings(self):
        root_name = property_record('name', b'root\0', b'R', b'\xa1')
        parent_name = property_record('name', b'parent\0', b'P', b'\xb2')
        sibling = node((property_record('name', b'sibling\0', b'S', b'\xc3'),))
        outside = node((property_record('name', b'outside\0', b'O', b'\xd4'),))
        original = node((root_name,), (node((parent_name,), (sibling,)), outside))
        addition = AppleTreeNode((('name', b'gic\0'),
                                  ('reg', struct.pack('<4I', 0x81000, 0x1000,
                                                      0x82000, 0x1000))), ())
        encoded = serialize_apple_tree(addition)
        expected = node((root_name,),
                        (node((parent_name,), (sibling, encoded)), outside))
        result = add_apple_child_bytes(original, ('root', 'parent'), addition)
        self.assertEqual(result, expected)
        self.assertEqual(remove_apple_subtree_bytes(result,
                                                     ('root', 'parent', 'gic')),
                         original)

    def test_child_insert_requires_unique_parent_and_name(self):
        root = property_record('name', b'root\0')
        parent = node((property_record('name', b'parent\0'),))
        original = node((root,), (parent,))
        addition = AppleTreeNode((('name', b'gic\0'),), ())
        for tree, path in ((original, ('root', 'missing')),
                           (node((root,), (parent, parent)), ('root', 'parent'))):
            with self.subTest(path=path), self.assertRaises(ValueError):
                add_apple_child_bytes(tree, path, addition)
        with self.assertRaises(ValueError):
            add_apple_child_bytes(node((root,), (parent,)),
                                  ('root',), AppleTreeNode((('name', b'parent\0'),), ()))
        for invalid in (AppleTreeNode((), ()),
                        AppleTreeNode((('name', b'gic'),), ()),
                        AppleTreeNode((('name', b'gic\0'), ('name', b'other\0')), ())):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                add_apple_child_bytes(original, ('root',), invalid)

    def test_inserts_before_children_and_round_trips_exact_raw_bytes(self):
        root_name = property_record('name', b'root\0', b'R', b'\xa1')
        target_name = property_record('name', b'target\0', b'T', b'\xb2')
        opaque = property_record('opaque', b'abc', b'O', b'\xc3')
        child = node((property_record('name', b'child\0', b'C', b'\xd4'),))
        sibling = node((property_record('name', b'sibling\0', b'S', b'\xe5'),))
        raw = node((root_name,), (node((target_name, opaque), (child,)), sibling))
        inserted = property_record('capability', b'\x00\xff\x12')
        expected = node((root_name,),
                        (node((target_name, opaque, inserted), (child,)), sibling))

        self.assertNotEqual(serialize_apple_tree(parse_apple_tree(raw)), raw)
        actual = add_apple_property_bytes(raw, ('root', 'target'),
                                          'capability', b'\x00\xff\x12')
        self.assertEqual(actual, expected)
        self.assertEqual(parse_apple_tree(actual).children[0].property('capability'),
                         b'\x00\xff\x12')
        self.assertEqual(remove_apple_property_bytes(
            actual, ('root', 'target'), 'capability'), raw)
        self.assertEqual(parse_apple_tree(raw).children[0].properties,
                         (('name', b'target\0'), ('opaque', b'abc')))

    def test_rejects_missing_ambiguous_and_existing_target(self):
        target = node((property_record('name', b'target\0'),))
        raw = node((property_record('name', b'root\0'),), (target,))
        duplicate = node((property_record('name', b'root\0'),),
                         (target, target))
        for tree, path, name in (
                (raw, ('root', 'missing'), 'new'),
                (duplicate, ('root', 'target'), 'new'),
                (raw, ('root', 'target'), 'name')):
            with self.subTest(path=path, name=name, duplicate=tree is duplicate):
                with self.assertRaises(ValueError):
                    add_apple_property_bytes(tree, path, name, b'x')
        existing = node((property_record('name', b'root\0'),
                         property_record('capability', b'old')))
        with self.assertRaises(ValueError):
            add_apple_property_bytes(existing, ('root',), 'capability', b'new')

    def test_rejects_invalid_path_name_value_and_malformed_tree(self):
        raw = node((property_record('name', b'root\0'),))
        for path in ((), [], 'root', None, ('root', ''), ('root', None),
                     ('root\0',), ('r\u00f3ot',)):
            with self.subTest(path=path), self.assertRaises(ValueError):
                add_apple_property_bytes(raw, path, 'capability', b'x')
        for name in ('', 'name', 'x' * 33, 'bad\0name', 'n\u00e3me', None):
            with self.subTest(name=name), self.assertRaises(ValueError):
                add_apple_property_bytes(raw, ('root',), name, b'x')
        for value in ('x', bytearray(b'x'), None):
            with self.subTest(value=value), self.assertRaises(ValueError):
                add_apple_property_bytes(raw, ('root',), 'capability', value)
        for broken in (raw[:-1], raw + b'X', struct.pack('<II', 0, 1),
                       'not bytes'):
            with self.subTest(broken=broken[:12]), self.assertRaises(ValueError):
                add_apple_property_bytes(broken, ('root',), 'capability', b'x')

    def test_rejects_node_count_and_result_size_overflow(self):
        name = property_record('name', b'root\0')
        full_node = node((name,) + tuple(property_record('filler', b'')
                                         for _ in range(1023)))
        self.assertEqual(len(parse_apple_tree(full_node).properties), 1024)
        with self.assertRaises(ValueError):
            add_apple_property_bytes(full_node, ('root',), 'capability', b'')

        children = tuple(node((property_record('name', f'child{i}\0'.encode()),) +
                              tuple(property_record('filler', b'')
                                    for _ in range(1023 if i < 15 else 1022)))
                         for i in range(16))
        full_tree = node((name,), children)
        self.assertEqual(sum(len(n.properties) for n in parse_apple_tree(full_tree).walk()),
                         16384)
        with self.assertRaises(ValueError):
            add_apple_property_bytes(full_tree, ('root',), 'capability', b'')

        blob = property_record('blob', b'x' * (MAX_TREE_BYTES - 8 - len(name) - 36))
        full_bytes = node((name, blob))
        self.assertEqual(len(full_bytes), MAX_TREE_BYTES)
        with self.assertRaises(ValueError):
            add_apple_property_bytes(full_bytes, ('root',), 'capability', b'')
        with self.assertRaises(ValueError):
            add_apple_property_bytes(node((name,)), ('root',),
                                     'capability', b'x' * (MAX_TREE_BYTES + 1))


if __name__ == '__main__':
    unittest.main()
