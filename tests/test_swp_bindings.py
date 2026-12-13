"""Original synthetic SWP metadata, emitter and original-byte guard tests."""
from copy import deepcopy
import hashlib
from pathlib import Path
import subprocess
import tempfile
import unittest

from applehv.kernel_entry import CONTRACTS
from applehv.native_bindings import select_bindings
from applehv.swp_bindings import (emit_swp_kernel_ops, swp_addresses,
                                  validate_swp_bindings, verify_swp_sites)

ROOT = Path(__file__).resolve().parents[1]


class SwpBindingsTests(unittest.TestCase):
    def profile(self, build='7E18'):
        return select_bindings(CONTRACTS[build].kernel_sha256, build)

    def test_exact_profiles_and_shared_saved_state(self):
        for build in ('4A102', '7E18'):
            profile = self.profile(build)
            binding = validate_swp_bindings(profile)
            self.assertEqual(binding['saved_state']['dfsr_offset'], 68)
            self.assertEqual(binding['saved_state']['dfar_offset'], 72)
            self.assertEqual(binding['entry']['current_thread_source'],
                             'r9' if build == '4A102' else 'tpidrprw')
            self.assertEqual(swp_addresses(profile)['current_thread'],
                             int(profile['storage_symbols']['current_thread']['address'], 16))

    def test_rejects_incomplete_and_unknown_contracts(self):
        for key in ('symbols', 'saved_state', 'entry', 'sites'):
            bad = self.profile(); bad['swp_binding'][key] = None
            with self.assertRaises(ValueError):
                validate_swp_bindings(bad)
        for key, value in [('version', True), ('version', 2),
                           ('policy', 'pretouch-copyout'), ('allowed_hook', 'kernel_undef_call')]:
            bad = self.profile(); bad['swp_binding'][key] = value
            with self.assertRaises(ValueError):
                validate_swp_bindings(bad)
        bad = self.profile(); bad['kernel_sha256'] = '0' * 64
        with self.assertRaises(ValueError):
            validate_swp_bindings(bad)

    def test_rejects_layout_source_states_and_guard_changes(self):
        for group, key, value in [('saved_state', 'dfsr_offset', 72),
                                  ('saved_state', 'register_stride', True),
                                  ('entry', 'current_thread_source', 'r9'),
                                  ('entry', 'data_abort_type', True),
                                  ('entry', 'restore_original_sp', 1)]:
            bad = self.profile(); bad['swp_binding'][group][key] = value
            with self.assertRaises(ValueError):
                validate_swp_bindings(bad)
        for key, value in [('address', '0xc006c185'), ('state', 'thumb'),
                           ('address', '0x40000000'), ('symbol', '_copyout')]:
            bad = self.profile(); bad['swp_binding']['symbols']['stock_undef'][key] = value
            with self.assertRaises(ValueError):
                validate_swp_bindings(bad)
        for key, value in [('address', '0xc006803c'), ('length', True),
                           ('length', 8), ('expected_bytes_sha256', '0' * 63)]:
            bad = self.profile(); bad['swp_binding']['sites']['kernel_undef_call'][key] = value
            with self.assertRaises(ValueError):
                validate_swp_bindings(bad)
        # Even valid metadata for the other build cannot supply its thread ABI.
        bad = self.profile(); bad['swp_binding'] = self.profile('4A102')['swp_binding']
        with self.assertRaises(ValueError):
            validate_swp_bindings(bad)

    def test_original_site_guard_callback_with_synthetic_bytes(self):
        profile = self.profile()
        memory = {}
        for index, site in enumerate(profile['swp_binding']['sites'].values()):
            data = bytes([index + 1]) * site['length']  # Original fixture, no firmware.
            memory[int(site['address'], 16)] = data
            site['expected_bytes_sha256'] = hashlib.sha256(data).hexdigest()
        self.assertTrue(verify_swp_sites(profile, lambda address, length: memory[address]))
        for address in memory:
            bad = deepcopy(memory); bad[address] = b'X' * len(memory[address])
            with self.assertRaises(ValueError):
                verify_swp_sites(profile, lambda address, length: bad[address])
        with self.assertRaises(ValueError):
            verify_swp_sites(profile, lambda address, length: memory[address][:-1])

    def test_generated_callback_data_compiles_for_both_profiles(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary)
            source = path / 'bindings.c'
            source.write_text(''.join(emit_swp_kernel_ops(self.profile(build), name)
                                     for build, name in [('4A102', 'old_ops'), ('7E18', 'new_ops')]))
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT / 'platform/native/pinephone-xnu-compat'),
                            '-c', str(source), '-o', str(path / 'bindings.o')],
                           check=True, capture_output=True)
        for name in ('bad;name', '1bad', '', None):
            with self.assertRaises(ValueError):
                emit_swp_kernel_ops(self.profile(), name)


if __name__ == '__main__':
    unittest.main()
