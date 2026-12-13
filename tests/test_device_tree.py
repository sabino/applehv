"""Synthetic legacy Apple device-tree inventory and malformed-input checks."""
import struct
import unittest

from applehv.device_tree import (AppleTreeNode, cpu_frequencies,
                                  parse_apple_tree, remove_apple_subtree_bytes,
                                  remove_apple_property_bytes,
                                  replace_apple_property,
                                  replace_apple_property_bytes,
                                  serialize_apple_tree)


def property_bytes(name, value):
    encoded = name.encode('ascii')
    if len(encoded) > 32:
        raise ValueError('Fixture name too long')
    return (encoded.ljust(32, b'\0') + struct.pack('<I', len(value)) +
            value + bytes(-len(value) % 4))


def node(properties, children=()):
    return (struct.pack('<II', len(properties), len(children)) +
            b''.join(property_bytes(k, v) for k, v in properties) +
            b''.join(children))


class AppleTreeTest(unittest.TestCase):
    def test_property_removal_preserves_raw_siblings_padding_and_children(self):
        name = b'name\0tail'.ljust(32, b'X') + struct.pack('<I', 5) + b'root\0abc'
        removed = property_bytes('optional', b'12345')
        retained = property_bytes('opaque', b'unchanged')
        child = node((('name', b'child\0'), ('optional', b'keep')))
        raw = struct.pack('<II', 3, 1) + name + removed + retained + child
        expected = struct.pack('<II', 2, 1) + name + retained + child
        self.assertEqual(remove_apple_property_bytes(raw, ('root',), 'optional'),
                         expected)
        self.assertEqual(parse_apple_tree(raw).property('optional'), b'12345')
        self.assertEqual(parse_apple_tree(expected).children[0].property('optional'),
                         b'keep')
        for path, key in (((), 'optional'), (('wrong',), 'optional'),
                          (('root',), 'missing'), (('root',), 'name')):
            with self.subTest(path=path, key=key), self.assertRaises(ValueError):
                remove_apple_property_bytes(raw, path, key)

    def test_property_removal_rejects_ambiguous_nodes_and_properties(self):
        target = node((('name', b'cpu\0'), ('optional', b'value')))
        duplicate_nodes = node((('name', b'root\0'),), (target, target))
        with self.assertRaises(ValueError):
            remove_apple_property_bytes(duplicate_nodes, ('root', 'cpu'), 'optional')
        duplicate_properties = node((('name', b'root\0'),
                                     ('optional', b'a'), ('optional', b'b')))
        with self.assertRaises(ValueError):
            remove_apple_property_bytes(duplicate_properties, ('root',), 'optional')

    def test_cpu_frequencies_from_nested_node(self):
        cpu = node((('name', b'cpu0\0'), ('device_type', b'cpu\0'),
                    ('timebase-frequency', struct.pack('<I', 6000000)),
                    ('fixed-frequency', struct.pack('<I', 24000000))))
        root = parse_apple_tree(node((('name', b'device-tree\0'),), (cpu,)))
        self.assertEqual([n.property('name') for n in root.walk()],
                         [b'device-tree\0', b'cpu0\0'])
        self.assertEqual(cpu_frequencies(root),
                         {'timebase-frequency': 6000000,
                          'fixed-frequency': 24000000})

    def test_malformed_tree_does_not_escape_bounds(self):
        valid = node((('name', b'root\0'),))
        for broken in (valid[:-1], valid + b'X',
                       struct.pack('<II', 1, 1) + valid[8:],
                       struct.pack('<II', 20000, 0) + valid[8:]):
            with self.subTest(broken=broken[:12]):
                with self.assertRaises(ValueError):
                    parse_apple_tree(broken)
        flagged = bytearray(valid)
        struct.pack_into('<I', flagged, 8 + 32, 0x80000005)
        with self.assertRaises(ValueError):
            parse_apple_tree(bytes(flagged))

    def test_repeated_property_is_retained_without_ambiguous_lookup(self):
        root = parse_apple_tree(node((('DeviceTree', b'one'),
                                      ('DeviceTree', b'two'))))
        self.assertEqual(root.properties,
                         (('DeviceTree', b'one'), ('DeviceTree', b'two')))
        with self.assertRaises(ValueError):
            root.property('DeviceTree')

    def test_requires_cpu_and_four_byte_frequency(self):
        root = parse_apple_tree(node((('name', b'root\0'),)))
        with self.assertRaises(ValueError):
            cpu_frequencies(root)
        malformed = parse_apple_tree(node((('device_type', b'cpu\0'),
                                           ('timebase-frequency', b'abc'))))
        with self.assertRaises(ValueError):
            cpu_frequencies(malformed)

    def test_writer_preserves_order_duplicates_and_binary_values(self):
        cpu = node((('name', b'cpu0\0'), ('device_type', b'cpu\0'),
                    ('timebase-frequency', struct.pack('<I', 6000000)),
                    ('binary', b'\x00\xff\x00')))
        cpus = node((('name', b'cpus\0'),), (cpu,))
        raw = node((('name', b'device-tree\0'), ('DeviceTree', b'one'),
                    ('DeviceTree', b'two'), ('empty', b'')),
                   (cpus,))
        tree = parse_apple_tree(raw)
        self.assertEqual(serialize_apple_tree(tree), raw)
        self.assertEqual(parse_apple_tree(serialize_apple_tree(tree)), tree)

    def test_unique_path_replacement_keeps_input_immutable(self):
        cpu = node((('name', b'cpu0\0'),
                    ('timebase-frequency', struct.pack('<I', 6000000))))
        cpus = node((('name', b'cpus\0'),), (cpu,))
        raw = node((('name', b'device-tree\0'),), (cpus,))
        original = parse_apple_tree(raw)
        changed = replace_apple_property(original,
                                         ('device-tree', 'cpus', 'cpu0'),
                                         'timebase-frequency',
                                         struct.pack('<I', 62500000))
        self.assertEqual(original.children[0].children[0].property_u32(
            'timebase-frequency'), 6000000)
        self.assertEqual(parse_apple_tree(serialize_apple_tree(changed))
                         .children[0].children[0].property_u32(
                             'timebase-frequency'), 62500000)
        with self.assertRaises(KeyError):
            replace_apple_property(original, ('wrong',), 'name', b'x')
        with self.assertRaises(ValueError):
            replace_apple_property(original, ('device-tree', 'cpus', 'cpu0'),
                                   'missing', b'x')

    def test_writer_rejects_unsupported_nodes_and_sizes(self):
        root = AppleTreeNode((('name', b'device-tree\0'),), ())
        for broken in (AppleTreeNode((('non-ascii-\xe9', b'x'),), ()),
                       AppleTreeNode((('bad\0name', b'x'),), ()),
                       AppleTreeNode((('x' * 33, b'x'),), ()),
                       AppleTreeNode((('name', b'x' * (1024 * 1024)),), ())):
            with self.subTest(broken=broken.properties[0][0]):
                with self.assertRaises(ValueError):
                    serialize_apple_tree(broken)
        shared = AppleTreeNode((), (root, root))
        self.assertEqual(len(parse_apple_tree(serialize_apple_tree(shared)).children), 2)
        with self.assertRaises(ValueError):
            replace_apple_property(root, (), 'name', b'x')

    def test_byte_replacement_preserves_noncanonical_input(self):
        name_field = b'name\0old-tail'.ljust(32, b'\0')
        name_record = name_field + struct.pack('<I', 5) + b'root\0' + b'\xaa' * 3
        clock_field = b'timebase-frequency\0tail'.ljust(32, b'\0')
        clock_record = clock_field + struct.pack('<I', 4) + struct.pack('<I', 6000000)
        original = struct.pack('<II', 2, 0) + name_record + clock_record
        self.assertNotEqual(serialize_apple_tree(parse_apple_tree(original)), original)
        replacement = struct.pack('<I', 62500000)
        changed = replace_apple_property_bytes(original, ('root',),
                                               'timebase-frequency', replacement)
        offset = len(original) - 4
        self.assertEqual(changed[:offset], original[:offset])
        self.assertEqual(changed[offset:], replacement)
        self.assertEqual(original[offset:], struct.pack('<I', 6000000))
        with self.assertRaises(ValueError):
            replace_apple_property_bytes(original, ('root',),
                                         'timebase-frequency', b'abc')
        with self.assertRaises(ValueError):
            replace_apple_property_bytes(original, ('wrong',),
                                         'timebase-frequency', replacement)
        duplicate = struct.pack('<II', 1, 2) + property_bytes('name', b'top\0')
        duplicate += original + node((('name', b'root\0'),))
        with self.assertRaises(ValueError):
            replace_apple_property_bytes(duplicate, ('top', 'root'),
                                         'timebase-frequency', replacement)

    def test_subtree_removal_preserves_all_other_bytes(self):
        name_field = b'name\0old-tail'.ljust(32, b'\0')
        name_record = name_field + struct.pack('<I', 5) + b'root\0' + b'\xaa' * 3
        target = node((('name', b'power\0'), ('value', b'abc')))
        sibling = node((('name', b'keep\0'), ('value', b'xyz')))
        original = struct.pack('<II', 1, 2) + name_record + target + sibling
        expected = struct.pack('<II', 1, 1) + name_record + sibling
        self.assertEqual(remove_apple_subtree_bytes(original, ('root', 'power')),
                         expected)
        self.assertNotEqual(original, expected)
        self.assertEqual(parse_apple_tree(original).children[0].property('name'),
                         b'power\0')
        for path in (('root',), ('root', 'missing'), ()):  # root is not removable
            with self.subTest(path=path), self.assertRaises(ValueError):
                remove_apple_subtree_bytes(original, path)
        duplicate = node((('name', b'root\0'),), (target, target))
        with self.assertRaises(ValueError):
            remove_apple_subtree_bytes(duplicate, ('root', 'power'))

    def test_subtree_selector_resolves_equal_name_siblings(self):
        flash = node((('name', b'flash-controller0\0'),
                      ('compatible', b'fmc,s5l8900x\0')),
                     (node((('name', b'disk@FF\0'),)),))
        ecc = node((('name', b'flash-controller0\0'),
                    ('compatible', b'rsecc,s5l8900x\0')))
        original = node((('name', b'root\0'),), (flash, ecc))
        with self.assertRaises(ValueError):
            remove_apple_subtree_bytes(original, ('root', 'flash-controller0'))
        changed = remove_apple_subtree_bytes(
            original, ('root', 'flash-controller0'),
            ('compatible', b'fmc,s5l8900x\0'))
        self.assertEqual(changed, node((('name', b'root\0'),), (ecc,)))
        self.assertEqual(remove_apple_subtree_bytes(
            changed, ('root', 'flash-controller0'),
            ('compatible', b'rsecc,s5l8900x\0')),
            node((('name', b'root\0'),)))
        self.assertEqual(parse_apple_tree(original).children[0].children[0]
                         .property('name'), b'disk@FF\0')
        for selector in (('compatible', b'wrong\0'),
                         ('compatible', b'wrong\0', b'extra'),
                         ('compatible', 'wrong')):
            with self.subTest(selector=selector), self.assertRaises(ValueError):
                remove_apple_subtree_bytes(
                    original, ('root', 'flash-controller0'), selector)


if __name__ == '__main__':
    unittest.main()
