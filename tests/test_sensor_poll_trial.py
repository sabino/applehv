"""Original finite raw-MPU trial lifecycle; no device or firmware inputs."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import zlib

from applehv.hardware_trial import link_flat
from applehv.sensor_build import build_sensor_candidate
from tests import test_sensor_bindings as binding_fixtures

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-sensors'


class SensorPollTrialTests(unittest.TestCase):
    def test_finite_trial_actual_transport_cadence_and_shutdown_gate(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        with tempfile.TemporaryDirectory(prefix='applehv-poll-trial-') as directory:
            target = Path(directory) / 'test'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                            '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            '-DAHV_SENSOR_POLL_HOST_TEST=1', '-DAHV_SENSOR_TRIAL_HOST_TEST=1',
                            '-I', str(SOURCE), str(ROOT / 'tests/sensor_poll_trial_test.c'),
                            *(str(SOURCE / name) for name in
                              ('trial_poll.c', 'sensor_poll_native.c', 'diagnostic_poll.c',
                               'mpu_diagnostic.c', 'a64_twi1.c', 'mpu6050.c')),
                            '-o', str(target)], check=True, capture_output=True, text=True)
            for case in ('guards', 'finite', 'sleeping', 'cadence', 'busy', 'start-stop',
                         'log-stop', 'fault', 'limit-fault', 'irq', 'foreign'):
                with self.subTest(case=case):
                    result = subprocess.run([str(target), case], capture_output=True,
                                            text=True, timeout=10)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout.strip(), 'SYNTHETIC_SENSOR_POLL_TRIAL_PASS')

    def test_arm_adapter_linked_fit_exports_zero_bss_and_overflow_rejection(self):
        profile, _, read = binding_fixtures.SensorBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-poll-trial-link-') as directory:
            root = Path(directory)
            kernel = root / 'kernel'
            kernel.write_bytes(b'original synthetic fixture kernel')
            with patch('applehv.sensor_build.select_sensor_bindings', return_value=profile), \
                 patch('applehv.sensor_build._reader', return_value=read):
                build = build_sensor_candidate(kernel, root / 'poll', component='diagnostic-poll')
            extra = root / 'trial-poll.o'
            subprocess.run(['clang', *build['flags'], '-c', str(SOURCE / 'trial_poll.c'),
                            '-o', str(extra)], check=True, capture_output=True, text=True)
            module = root / 'sensor-trial.o'
            subprocess.run(['ld.lld', '-r', str(root / 'poll/sensor-diagnostic-poll.o'),
                            str(extra), '-o', str(module)], check=True, capture_output=True, text=True)
            undefined = subprocess.run(['llvm-nm', '--undefined-only', str(module)], check=True,
                                       capture_output=True, text=True).stdout
            self.assertEqual(undefined.strip(), '')
            record = link_flat(module, root / 'linked', 0xc07e8000, 0xc07f0000,
                               'ahv_sensor_trial_start')
            flat = Path(record['path']).read_bytes()
            self.assertLessEqual(record['bytes'], 32768)
            self.assertGreater(record['bytes'], build['module_sections']['allocated_bytes'])
            self.assertEqual(len(flat), record['bytes'])
            self.assertEqual(record['sha256'], hashlib.sha256(flat).hexdigest())
            self.assertEqual(record['crc32'], zlib.crc32(flat))
            for name in ('start', 'tick', 'stop', 'report'):
                address = record['symbols'][f'ahv_sensor_trial_{name}']
                self.assertEqual(address & 3, 0)
                self.assertTrue(record['base'] <= address < record['base'] + len(flat))
            for name in ('start', 'tick', 'stop', 'report'):
                self.assertIn(f'ahv_sensor_poll_{name}', record['symbols'])
            # The trial's cached report state is zero initialized in the flat
            # image, including BSS; mapping only ELF file bytes is insufficient.
            self.assertEqual(flat[-64:], bytes(64))
            self.assertEqual(record['symbols']['module_end'], record['base'] + len(flat))
            with self.assertRaises(subprocess.CalledProcessError):
                link_flat(module, root / 'overflow', 0xc07e8000, 0xc07e9000,
                          'ahv_sensor_trial_start')
            self.assertFalse((root / 'overflow/module.bin').exists())
