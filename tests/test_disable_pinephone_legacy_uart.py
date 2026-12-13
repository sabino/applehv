"""The phone UART edit leaves every other Apple-tree byte intact."""

import unittest

from applehv.device_tree import AppleTreeNode, serialize_apple_tree
from scripts.disable_pinephone_legacy_uart import disable_uart0, OLD, NEW, REG


class DisableLegacyUartTests(unittest.TestCase):
    def test_only_uart0_compatible_changes(self):
        uart = AppleTreeNode((('name', b'uart0\0'), ('compatible', OLD),
                              ('reg', REG)), ())
        arm = AppleTreeNode((('name', b'arm-io\0'),), (uart,))
        tree = AppleTreeNode((('name', b'device-tree\0'),
                              ('sentinel', b'keep me')), (arm,))
        source = serialize_apple_tree(tree)
        result = disable_uart0(source)
        self.assertEqual(len(result), len(source))
        self.assertEqual(result, source.replace(OLD, NEW, 1))

    def test_unexpected_register_is_rejected(self):
        uart = AppleTreeNode((('name', b'uart0\0'), ('compatible', OLD),
                              ('reg', b'wrong\0\0\0')), ())
        arm = AppleTreeNode((('name', b'arm-io\0'),), (uart,))
        tree = AppleTreeNode((('name', b'device-tree\0'),), (arm,))
        with self.assertRaises(ValueError):
            disable_uart0(serialize_apple_tree(tree))
