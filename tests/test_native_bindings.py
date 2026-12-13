"""Exact build selection and synthetic native table boundary checks."""
from copy import deepcopy
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.kernel_entry import CONTRACTS
from applehv.native_bindings import (aes_addresses, emit_aes_layout,
                                     emit_storage_layout, select_bindings,
                                     storage_addresses, validate_aes_layout,
                                     validate_storage_layout)

ROOT = Path(__file__).resolve().parents[1]


class NativeBindingsTest(unittest.TestCase):
    def test_selects_exact_content_and_rejects_conflicting_build(self):
        for build, contract in CONTRACTS.items():
            profile = select_bindings(contract.kernel_sha256)
            self.assertEqual(profile['build'], build)
            other = next(name for name in CONTRACTS if name != build)
            with self.assertRaises(ValueError):
                select_bindings(contract.kernel_sha256, other)
        for sha, build in [('0' * 64, None),
                           (CONTRACTS['7E18'].kernel_sha256, 'unknown')]:
            with self.assertRaises(ValueError):
                select_bindings(sha, build)

    def test_recorded_common_slots_and_extents(self):
        for build, sizes, common, allocation in (
                ('4A102', (0x3ac, 0x50), (8, 12, 0x24), 0x4c),
                ('7E18', (0x3b8, 0x48), (0, 4, 0x1c), 0x44)):
            layout = select_bindings(CONTRACTS[build].kernel_sha256)['storage_layout']
            self.assertEqual((layout['object_table_bytes'],
                              layout['meta_table_bytes']), sizes)
            self.assertEqual(tuple(layout['object_slots'][name]
                                   for name in ('destruct', 'delete', 'get_meta')), common)
            self.assertEqual(layout['meta_slots']['alloc'], allocation)
            self.assertEqual(layout['object_slots']['max_read'], 0x384)
            self.assertEqual(layout['object_slots']['max_write'], 0x388)

    def test_rejects_malformed_metadata(self):
        base = select_bindings(CONTRACTS['7E18'].kernel_sha256)['storage_layout']
        for key, value in [('object_bytes', True), ('meta_bytes', 0x100),
                           ('meta_parent_offset', 20), ('object_table_bytes', 0x3b9)]:
            bad = deepcopy(base)
            bad[key] = value
            with self.assertRaises(ValueError):
                validate_storage_layout(bad)
        for value in (4, 3, 0x3b8):
            bad = deepcopy(base)
            bad['object_slots']['destruct'] = value
            with self.assertRaises(ValueError):
                validate_storage_layout(bad)
        bad = deepcopy(base)
        del bad['meta_slots']['alloc']
        with self.assertRaises(ValueError):
            validate_storage_layout(bad)

    def test_generated_identifier_is_bounded(self):
        profile = select_bindings(CONTRACTS['4A102'].kernel_sha256)
        with self.assertRaises(ValueError):
            emit_storage_layout(profile, 'x; bad')

    def test_symbol_states_and_optional_registry_are_not_interchangeable(self):
        for build in ('4A102', '7E18'):
            profile = select_bindings(CONTRACTS[build].kernel_sha256)
            addresses = storage_addresses(profile)
            self.assertEqual(addresses['queue_lock'] & 3, 0)
            self.assertEqual(addresses['object_construct'] & 1, 1)
            self.assertEqual(bool(addresses['register_kext']), build == '7E18')
        for role, address, state in [('object_vtable', '0xc0000001', 'thumb'),
                                     ('queue_lock', '0xc0000001', 'arm'),
                                     ('register_kext', '0x0', 'absent')]:
            bad = deepcopy(profile)
            bad['storage_symbols'][role].update(address=address, state=state)
            with self.assertRaises(ValueError):
                storage_addresses(bad)

    def test_native_copy_bounds_inherited_tail_and_atomic_rejection(self):
        self.check_native_layout('storage', 'pinephone-xnu-storage', emit_storage_layout,
                                 'storage layout bounds and inheritance: PASS')

    def test_aes_copy_bounds_and_command_field_geometry(self):
        self.check_native_layout('aes', 'pinephone-xnu-crypto', emit_aes_layout,
                                 'AES layout bounds, inheritance and command fields: PASS')

    def test_aes_geometry_and_kernel_entry_states(self):
        old, new = (select_bindings(CONTRACTS[build].kernel_sha256)
                    for build in ('4A102', '7E18'))
        self.assertEqual(aes_addresses(old)['object_construct'] & 3, 0)
        self.assertEqual(aes_addresses(new)['object_construct'] & 1, 1)
        for profile, size, read, limit, alignment in [(old, 0xa0, 0x90, 0x78, 0),
                                                     (new, 0xac, 0x8c, 0x7c, 0x70)]:
            layout = profile['aes_layout']
            self.assertEqual(layout['object_bytes'], size)
            self.assertEqual(layout['descriptor_read_slot'], read)
            self.assertEqual(layout['max_bytes_offset'], limit)
            self.assertEqual(layout['physical_alignment_offset'], alignment)
            self.assertEqual(layout['command_fields']['status'], 0x3c)
            self.assertEqual(layout['command_fields']['refcon'], 0x44)
        for key, value in [('command_bytes', 0x44), ('max_bytes_offset', 0x6c),
                           ('descriptor_read_slot', 0x90), ('object_bytes', 0xac + 1)]:
            bad = deepcopy(new['aes_layout'])
            bad[key] = value
            with self.assertRaises(ValueError):
                validate_aes_layout(bad)
        bad = deepcopy(new['aes_layout'])
        bad['command_fields']['status'] = 0
        with self.assertRaises(ValueError):
            validate_aes_layout(bad)

    def test_aes_optional_alignment_field_rejects_overlap_and_invalid_geometry(self):
        for build in ('4A102', '7E18'):
            layout = select_bindings(CONTRACTS[build].kernel_sha256)['aes_layout']
            for value in (True, False, None, -4, 3, layout['object_bytes'],
                          layout['sync_limit_offset'], layout['max_bytes_offset']):
                bad = deepcopy(layout)
                bad['physical_alignment_offset'] = value
                with self.subTest(build=build, offset=value):
                    with self.assertRaises(ValueError):
                        validate_aes_layout(bad)
            bad = deepcopy(layout)
            del bad['physical_alignment_offset']
            with self.assertRaises(ValueError):
                validate_aes_layout(bad)

    def check_native_layout(self, fixture, adapter, emit, marker):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('Host C compiler unavailable')
        storage = ROOT / 'platform/native' / adapter
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            generated = directory / 'layouts.c'
            generated.write_text(''.join(emit(
                select_bindings(CONTRACTS[build].kernel_sha256), name)
                for build, name in [('4A102', 'fixture_4a102'), ('7E18', 'fixture_7e18')]))
            executable = directory / 'layout-test'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(storage), str(storage / 'layout.c'),
                            str(ROOT / 'tests' / f'{fixture}_layout_test.c'), str(generated),
                            '-o', str(executable)], check=True, capture_output=True)
            result = subprocess.run([str(executable)], check=True,
                                    capture_output=True, text=True)
            self.assertIn(marker, result.stdout)


if __name__ == '__main__':
    unittest.main()
