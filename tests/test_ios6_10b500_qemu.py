"""Synthetic layout/guard tests; these do not require or redistribute firmware."""
import copy
import struct
import unittest
from unittest.mock import patch

from applehv import ios6_10b500_qemu as port
from applehv.device_tree import AppleTreeNode, parse_apple_tree, serialize_apple_tree


class Ios6QemuTests(unittest.TestCase):
    def fixture(self):
        return b'original', {
            'cpu_type': 12, 'cpu_subtype': 9,
            'commands': [
                {'command': 1, 'name': '__TEXT', 'vmaddr': port.ENTRY_VIRTUAL,
                 'vmsize': 16, 'fileoff': 0, 'filesize': 8},
                {'command': 5, 'states': [{'decoded': True,
                                          'registers': {'pc': port.ENTRY_VIRTUAL}}]},
            ]}

    def test_exact_build_hash_guard(self):
        binary, info = self.fixture()
        with self.assertRaisesRegex(ValueError, 'preserved'):
            port.stage_kernel(binary, info)

    def test_file_backed_bytes_and_bss_are_distinct(self):
        binary, info = self.fixture()
        staged = port.stage_kernel(binary, info, enforce_hash=False)
        offset = port.ENTRY_VIRTUAL - port.VIRTUAL_BASE
        self.assertEqual(staged[:offset], bytes(offset))
        self.assertEqual(staged[offset:offset + 8], binary)
        self.assertEqual(staged[offset + 8:], bytes(8))

    def test_overlap_and_ram_escape_are_rejected(self):
        binary, info = self.fixture()
        collision = copy.deepcopy(info['commands'][0])
        collision['vmaddr'] += 4
        info['commands'].append(collision)
        with self.assertRaisesRegex(ValueError, 'Overlapping'):
            port.stage_kernel(binary, info, enforce_hash=False)
        info['commands'].pop()
        info['commands'][0]['vmaddr'] = port.VIRTUAL_BASE + port.MAX_KERNEL_BYTES - 4
        with self.assertRaisesRegex(ValueError, 'layout'):
            port.stage_kernel(binary, info, enforce_hash=False)

    def test_truncated_file_or_unbacked_entry_is_rejected(self):
        binary, info = self.fixture()
        with self.assertRaisesRegex(ValueError, 'layout'):
            port.stage_kernel(binary[:4], info, enforce_hash=False)
        info['commands'][0]['filesize'] = 2
        with self.assertRaisesRegex(ValueError, 'file-backed'):
            port.stage_kernel(binary, info, enforce_hash=False)

    def test_measured_bootargs_version_tables_and_tree_pointer(self):
        args = port.synthetic_bootargs(57856)
        self.assertEqual(struct.unpack_from('<HH', args), (1, 5))
        self.assertEqual(struct.unpack_from('<4I', args, 4),
                         (port.VIRTUAL_BASE, port.PHYSICAL_BASE, port.MEMORY_BYTES,
                          port.TABLE_PHYSICAL))
        self.assertEqual(struct.unpack_from('<2I', args, 0x30),
                         (port.VIRTUAL_BASE + port.TREE_PHYSICAL - port.PHYSICAL_BASE,
                          57856))
        self.assertEqual(port.TABLE_BYTES, 0xa000)
        self.assertLessEqual(port.TABLE_PHYSICAL + port.TABLE_BYTES,
                             port.PHYSICAL_BASE + port.MEMORY_BYTES)
        for command in ('x' * 256, 'bad\0argument'):
            with self.assertRaises(ValueError):
                port.synthetic_bootargs(57856, command)

    def test_decoded_block_or_trace_banner_is_not_uart_acceptance(self):
        trace = ('0x50086084: mov r1, #0\n0x802b9768: push {lr}\n'
                 'Darwin Kernel Version 13.0.0: xnu-2107.7.55.2.2\n')
        evidence = port.classify_trace(trace)
        self.assertTrue(evidence['decoded_blocks']['physical_entry'])
        self.assertFalse(evidence['authentic_darwin_banner'])
        self.assertFalse(evidence['scheduler_progress_proven'])
        self.assertFalse(evidence['launchd_observed'])
        evidence = port.classify_trace(trace,
            'Darwin Kernel Version 13.0.0: test; xnu-2107.7.55.2.2~1/RELEASE_ARM_S5L8920X')
        self.assertTrue(evidence['authentic_darwin_banner'])

    def test_panic_version_metadata_cannot_pass_the_startup_banner_gate(self):
        version = ('Darwin Kernel Version 13.0.0: synthetic fixture; '
                   'xnu-2107.7.55.2.2~1/RELEASE_ARM_S5L8920X')
        metadata = ('driver start\n\rpanic(cpu 0 caller 0x80000000): abort\n\r'
                    'Debugger message: panic\n\rKernel version: ' + version + '\n\r')
        evidence = port.classify_trace('', metadata)
        self.assertFalse(evidence['authentic_darwin_banner'])
        self.assertTrue(evidence['kernel_version_in_panic_metadata'])
        # Even a standalone version after the panic cannot count as startup.
        self.assertFalse(port.classify_trace('', metadata + version)[
            'authentic_darwin_banner'])
        # A genuine pre-panic startup line remains independent evidence.
        evidence = port.classify_trace('', version + '\n\r' + metadata)
        self.assertTrue(evidence['authentic_darwin_banner'])
        self.assertTrue(evidence['kernel_version_in_panic_metadata'])
        self.assertFalse(port.classify_trace('', 'Kernel version: ' + version)[
            'authentic_darwin_banner'])

    def test_lazy_vfp_undefined_is_not_claimed_as_privileged_register_failure(self):
        trace = ('0x8024dff8: vmov.i32 d16,#0\n'
                 'Taking exception 1 [Undefined Instruction]\n')
        evidence = port.classify_trace(trace)
        self.assertEqual(evidence['unsupported_system_registers'], [])
        self.assertEqual(evidence['exceptions'], ['1 [Undefined Instruction]'])

    def test_console_rejects_overlap_escape_and_preserves_other_bytes(self):
        original = bytes([0x5a]) * 0x300000
        base = port.CONSOLE_CODE_VIRTUAL
        symbols = {'ios6_console_entry': base, 'ios6_serial_init': base + 8,
                   'ios6_serial_putc': base + 12, 'ios6_serial_getc': base + 16,
                   'ios6_console_putc': base + 20}
        code = bytes([0x42]) * 32
        result, changes = port.console_veneers(original, symbols, code)
        self.assertEqual(len(original), len(result))
        cursor = 0
        for change in sorted(changes, key=lambda item: int(item['address'], 16)):
            start = int(change['address'], 16) - port.VIRTUAL_BASE
            self.assertEqual(result[cursor:start], original[cursor:start])
            cursor = start + change['length']
        self.assertEqual(result[cursor:], original[cursor:])
        with self.assertRaisesRegex(ValueError, 'escape'):
            port.console_veneers(b'tiny', symbols, code)
        with self.assertRaisesRegex(ValueError, 'footprint'):
            port.console_veneers(original, symbols, bytes(port.CONSOLE_CODE_BYTES + 1))
        symbols['ios6_serial_getc'] = port.MODULE_VIRTUAL
        with self.assertRaisesRegex(ValueError, 'executable footprint'):
            port.console_veneers(original, symbols, code)

    def test_timer_rejects_aligned_away_entry_and_oversize_code(self):
        original = bytes(0x300000)
        with self.assertRaisesRegex(ValueError, 'footprint'):
            port.timer_adapter(original, {'ios6_timer_entry': port.TIMER_CODE_VIRTUAL + 4}, b'code')
        with self.assertRaisesRegex(ValueError, 'footprint'):
            port.timer_adapter(original, {'ios6_timer_entry': port.TIMER_CODE_VIRTUAL},
                               bytes(port.TIMER_CODE_BYTES + 1))

    def tree_fixture(self, proxy=bytes(8192)):
        chosen = AppleTreeNode((('name', b'chosen\0'), ('marker', b'x'),
                                ('nvram-proxy-data', proxy), ('keep', b'keep\0')), ())
        options = AppleTreeNode((('name', b'options\0'), ('keep-option', b'synthetic\0')), ())
        root = AppleTreeNode((('name', b'device-tree\0'),), (chosen, options))
        return root, serialize_apple_tree(root)

    def test_blank_nvram_omission_preserves_options_records_and_nonzero_padding(self):
        root, raw = self.tree_fixture()
        data = bytearray(raw)
        marker = data.index(b'marker'.ljust(32, b'\0'))
        data[marker + 37:marker + 40] = bytes([0xa5, 0xb6, 0xc7])
        data = bytes(data)
        original = data
        with patch.object(port, 'TREE_SHA256', port.sha256(data)):
            result = port.omit_archived_blank_nvram_proxy(data)
        property_start = data.index(b'nvram-proxy-data'.ljust(32, b'\0'))
        chosen_start = 8 + 36 + 12  # Root header, name record and padded value.
        expected = bytearray(data)
        struct.pack_into('<I', expected, chosen_start, 3)
        del expected[property_start:property_start + 36 + 8192]
        self.assertEqual(result, bytes(expected))
        self.assertEqual(data, original)
        changed = parse_apple_tree(result)
        self.assertEqual(changed.children[1], root.children[1])
        self.assertEqual(changed.children[0].property('marker'), b'x')
        with self.assertRaises(KeyError):
            changed.children[0].property('nvram-proxy-data')

    def test_nvram_omission_rejects_wrong_hash_nonzero_wrong_width_and_ambiguity(self):
        root, data = self.tree_fixture()
        with self.assertRaisesRegex(ValueError, 'preserved'):
            port.omit_archived_blank_nvram_proxy(data)
        for proxy in [bytes(8191), b'\x01' + bytes(8191)]:
            _, wrong = self.tree_fixture(proxy)
            with patch.object(port, 'TREE_SHA256', port.sha256(wrong)):
                with self.assertRaisesRegex(ValueError, '8192 zero'):
                    port.omit_archived_blank_nvram_proxy(wrong)
        chosen, options = root.children
        duplicate_property = AppleTreeNode(chosen.properties +
                                           (('nvram-proxy-data', bytes(8192)),), ())
        cases = [AppleTreeNode(root.properties, (chosen, chosen, options)),
                 AppleTreeNode(root.properties, (duplicate_property, options)),
                 AppleTreeNode(root.properties, (chosen,))]
        for invalid in cases:
            wrong = serialize_apple_tree(invalid)
            with patch.object(port, 'TREE_SHA256', port.sha256(wrong)):
                with self.assertRaises(ValueError):
                    port.omit_archived_blank_nvram_proxy(wrong)


if __name__ == '__main__':
    unittest.main()
