"""Reviewed partition ABI selection and original synthetic policy controls."""
from copy import deepcopy
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.kernel_entry import CONTRACTS
from applehv.native_bindings import select_bindings
from applehv.partition_policy import (emit_partition_policy_header,
                                     validate_partition_policy)
from scripts.run_partition_policy_probe import PASS_LINES, validate_output

ROOT = Path(__file__).resolve().parents[1]


class PartitionPolicyTest(unittest.TestCase):
    def profiles(self):
        return [select_bindings(CONTRACTS[build].kernel_sha256)
                for build in ('4A102', '7E18')]

    def test_exact_build_geometry_and_original_assignment_flags(self):
        for profile, id_offset, register, sets_flags in zip(
                self.profiles(), (0x28, 0x34), ('r0', 'r8'), (True, False)):
            policy = validate_partition_policy(profile)
            self.assertEqual(policy['partition_id_stack_offset'], id_offset)
            self.assertEqual(policy['writable_stack_offset'], 0x14)
            self.assertEqual(policy['writable_register'], register)
            self.assertEqual(policy['replay_assignment']['sets_flags'], sets_flags)
            header = emit_partition_policy_header(profile)
            self.assertIn(f'AHV_PARTITION_WRITABLE_REGISTER {register}', header)
            self.assertNotIn('ahv_partition_policy_resume', header)
            self.assertNotIn(policy['hook_address'], header)
        bad = self.profiles()[0]
        bad['kernel_sha256'] = CONTRACTS['7E18'].kernel_sha256
        with self.assertRaises(ValueError):
            validate_partition_policy(bad)

    def test_rejects_wrong_slots_register_injection_and_site_geometry(self):
        for profile in self.profiles():
            for key, value in (
                    ('writable_stack_offset', 0xc), ('partition_id_stack_offset', 0x14),
                    ('partition_id_stack_offset', True), ('partition_id_stack_offset', 0x100),
                    ('writable_register', 'r0; bad'), ('instruction_state', 'arm'),
                    ('displaced_bytes', 4.0), ('displaced_sha256', '0' * 63),
                    ('hook_address', '0xc0000001'), ('resume_address', '0xc0000002'),
                    ('media_init_register', 'lr'), ('media_init_slot', 0x14)):
                bad = deepcopy(profile)
                bad['partition_policy'][key] = value
                with self.subTest(build=profile['build'], key=key, value=value):
                    with self.assertRaises(ValueError):
                        emit_partition_policy_header(bad)
            for missing in ('partition_policy', 'kernel_sha256', 'build'):
                bad = deepcopy(profile)
                del bad[missing]
                with self.assertRaises(ValueError):
                    validate_partition_policy(bad)
            bad = deepcopy(profile)
            bad['partition_policy']['replay_assignment']['sets_flags'] = 1
            with self.assertRaises(ValueError):
                validate_partition_policy(bad)

    def test_native_rule_preserves_nonroot_values_and_bounds_diagnostics(self):
        compiler = shutil.which('cc')
        if compiler is None:
            self.skipTest('Host C compiler unavailable')
        native = ROOT / 'platform/native/pinephone-xnu-storage'
        with tempfile.TemporaryDirectory() as directory:
            for enabled in (0, 1):
                executable = Path(directory) / f'policy-{enabled}'
                subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Werror',
                    f'-DAHV_PARTITION_POLICY_DIAGNOSTICS={enabled}', '-I', str(native),
                    str(native / 'partition_policy.c'), str(ROOT / 'tests/partition_policy_test.c'),
                    '-o', str(executable)], capture_output=True, check=True)
                result = subprocess.run([str(executable)], capture_output=True,
                                        check=True, text=True)
                self.assertEqual(result.stdout, 'partition policy restriction and diagnostics: PASS\n')

    def test_cpu_probe_requires_every_check_and_rejects_faults(self):
        complete = '\n'.join(PASS_LINES) + '\n'
        self.assertTrue(validate_output(complete))
        for line in PASS_LINES:
            self.assertFalse(validate_output(complete.replace(line + '\n', '')))
        self.assertFalse(validate_output(complete + PASS_LINES[0] + '\n'))
        self.assertFalse(validate_output(complete + 'PARTITION_POLICY_CPU_FAIL\n'))
        self.assertTrue(validate_output('PARTITION_POLICY_CPU_FAIL\n', negative=True))
        self.assertFalse(validate_output(complete, negative=True))
        self.assertFalse(validate_output('PARTITION_POLICY_CPU_FAULT\n', negative=True))


if __name__ == '__main__':
    unittest.main()
