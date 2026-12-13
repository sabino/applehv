"""Original synthetic CPU metadata rejection and exact-build selection tests."""
from copy import deepcopy
import unittest

from applehv.cpu_bindings import cpu_addresses, validate_cpu_bindings
from applehv.kernel_entry import CONTRACTS
from applehv.native_bindings import select_bindings


class CpuBindingsTest(unittest.TestCase):
    def test_both_builds_resolve_consistent_reset_and_entry_facts(self):
        for build in ('4A102', '7E18'):
            profile = select_bindings(CONTRACTS[build].kernel_sha256, build)
            addresses = cpu_addresses(profile)
            self.assertEqual(addresses['__start'], CONTRACTS[build].entry_virtual)
            self.assertEqual(addresses['_arm_vm_init'] & ~1,
                             CONTRACTS[build].arm_vm_init_virtual)
            self.assertEqual(addresses['_Reset_low_ppmr'],
                             addresses['_ExceptionLowVectorsBase'] + 0x30)
            self.assertEqual(addresses['_sleep_enable'] is None, build == '7E18')
            self.assertEqual(addresses['_set_mmu_ttb_alternate'] is None, build == '4A102')
            self.assertEqual(profile['cpu_lifecycle']['thread_cpu_data']['source'],
                             'r9' if build == '4A102' else 'tpidrprw')

    def test_rejects_missing_or_unknown_policy_and_facts(self):
        base = select_bindings(CONTRACTS['7E18'].kernel_sha256)
        for key, value in [('version', True), ('version', 2), ('policy', 'resume-enabled')]:
            bad = deepcopy(base)
            bad['cpu_lifecycle'][key] = value
            with self.assertRaises(ValueError):
                validate_cpu_bindings(bad)
        for group, key in [('symbols', '_cpu_sleep'), ('sites', 'ppmr_restore')]:
            bad = deepcopy(base)
            del bad['cpu_lifecycle'][group][key]
            with self.assertRaises(ValueError):
                validate_cpu_bindings(bad)
        bad = deepcopy(base)
        bad['cpu_lifecycle']['symbols']['_cpu_sleep'] = {'state': 'absent'}
        with self.assertRaises(ValueError):
            validate_cpu_bindings(bad)

    def test_rejects_bad_states_ranges_site_guards_and_thread_abi(self):
        base = select_bindings(CONTRACTS['7E18'].kernel_sha256)
        for name, address, state in [('_cpu_sleep', '0xc0062165', 'thumb'),
                                      ('_arm_vm_init', '0xc0062d60', 'arm'),
                                      ('_ppmr_reg', '0xc022d22c', 'arm'),
                                      ('__start', '0x40069040', 'arm'),
                                      ('__start', '0xc0069041', 'arm')]:
            bad = deepcopy(base)
            bad['cpu_lifecycle']['symbols'][name] = {'address': address, 'state': state}
            with self.assertRaises(ValueError):
                validate_cpu_bindings(bad)
        for key, value in [('length', True), ('length', 8),
                           ('expected_bytes_sha256', '0' * 63),
                           ('address', '0xc006917c')]:
            bad = deepcopy(base)
            bad['cpu_lifecycle']['sites']['ppmr_restore'][key] = value
            with self.assertRaises(ValueError):
                validate_cpu_bindings(bad)
        bad = deepcopy(base)
        bad['cpu_lifecycle']['thread_cpu_data']['offset'] = 0x2a0
        with self.assertRaises(ValueError):
            validate_cpu_bindings(bad)

    def test_rejects_cross_build_thread_tuple_and_hash_substitution(self):
        profiles = [select_bindings(CONTRACTS[build].kernel_sha256)
                    for build in ('4A102', '7E18')]
        for own, other in (profiles, profiles[::-1]):
            bad = deepcopy(own)
            bad['cpu_lifecycle']['thread_cpu_data'] = deepcopy(
                other['cpu_lifecycle']['thread_cpu_data'])
            with self.assertRaises(ValueError):
                validate_cpu_bindings(bad)
            bad = deepcopy(own)
            bad['kernel_sha256'] = other['kernel_sha256']
            with self.assertRaises(ValueError):
                validate_cpu_bindings(bad)


if __name__ == '__main__':
    unittest.main()
