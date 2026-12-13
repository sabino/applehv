import copy
import hashlib
import unittest

from applehv.kernel_entry import CONTRACTS
from applehv.usb_bindings import (METHODS, emit_usb_header, select_usb_bindings,
                                  validate_usb_bindings, verify_usb_prefixes)


class UsbBindingTests(unittest.TestCase):
    def profile(self):
        return select_usb_bindings(CONTRACTS['7E18'].kernel_sha256, '7E18')

    def synthetic_fixture(self):
        p = copy.deepcopy(self.profile())
        memory = {}
        for r in p['symbols'].values():
            address = int(r['address'], 16) & ~1
            for offset in range(16):
                memory[address + offset] = (address + offset) & 255
        table = int(p['symbols']['controller_vtable']['address'], 16)
        for offset in range(p['layout']['vtable_bytes']):
            memory[table + offset] = 0x69
        for name, key in METHODS.items():
            raw = int(p['symbols'][name]['address'], 16).to_bytes(4, 'little')
            for offset, byte in enumerate(raw):
                memory[table + p['layout'][key] + offset] = byte

        def read(address, length):
            try:
                return bytes(memory[address + offset] for offset in range(length))
            except KeyError:
                return b''
        for r in p['symbols'].values():
            r['prefix_sha256'] = hashlib.sha256(read(int(r['address'], 16) & ~1, 16)).hexdigest()
        p['vtable_sha256'] = hashlib.sha256(read(table, p['layout']['vtable_bytes'])).hexdigest()
        return p, memory, read

    def test_no_legacy_or_unknown_identity_fallback(self):
        for sha, build in (('0' * 64, '7E18'),
                           (CONTRACTS['7E18'].kernel_sha256, '4A102'),
                           (CONTRACTS['4A102'].kernel_sha256, '4A102')):
            with self.assertRaises(ValueError):
                select_usb_bindings(sha, build)

    def test_publication_and_layout_cannot_be_enabled_by_metadata(self):
        p = self.profile(); p['native_publication_ready'] = True
        with self.assertRaisesRegex(ValueError, 'cannot be enabled'):
            validate_usb_bindings(p)
        for key, value in (('object_bytes', 0x144), ('endpoint_numbers', 16),
                           ('request_actual_offset', 0x1c), ('release_slot', True)):
            p = self.profile(); p['layout'][key] = value
            with self.assertRaisesRegex(ValueError, 'layout'):
                validate_usb_bindings(p)

    def test_full_vtable_and_function_prefixes_fail_closed(self):
        p, memory, read = self.synthetic_fixture()
        verify_usb_prefixes(p, read)
        table = int(p['symbols']['controller_vtable']['address'], 16)
        memory[table + p['layout']['hardware_last_slot']] ^= 1
        with self.assertRaisesRegex(ValueError, 'Full USB vtable'):
            verify_usb_prefixes(p, read)
        p, memory, read = self.synthetic_fixture()
        address = int(p['symbols']['constructor']['address'], 16)
        memory[address] ^= 1
        with self.assertRaisesRegex(ValueError, 'prefix.*constructor'):
            verify_usb_prefixes(p, read)

    def test_runtime_guard_omits_mutable_metaclass_but_guards_its_vtable(self):
        p, _, read = self.synthetic_fixture()
        header = emit_usb_header(p, read)
        self.assertIn('#define AHV_USB_NATIVE_PUBLICATION_READY 0\n', header)
        guards = header.split('usb_guards[] = {', 1)[1]
        meta = int(p['symbols']['controller_meta']['address'], 16)
        vt = int(p['symbols']['controller_meta_vtable']['address'], 16)
        self.assertNotIn(f'{{{meta:#x}u,', guards)
        self.assertIn(f'{{{vt:#x}u, 16u,', guards)

    def test_interrupt_context_binding_is_required_and_prefix_guarded(self):
        p, memory, read = self.synthetic_fixture()
        address = int(p['symbols']['at_interrupt_context']['address'], 16)
        self.assertEqual(address, 0xc0069649)
        self.assertEqual(p['symbols']['at_interrupt_context']['state'], 'thumb')
        memory[address & ~1] ^= 1
        with self.assertRaisesRegex(ValueError, 'prefix.*at_interrupt_context'):
            verify_usb_prefixes(p, read)
        p = self.profile(); del p['symbols']['at_interrupt_context']
        with self.assertRaisesRegex(ValueError, 'Incomplete USB ABI symbols'):
            validate_usb_bindings(p)


if __name__ == '__main__':
    unittest.main()
