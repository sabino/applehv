"""Sensor-only parent ABI, genuine cleanup errors and closed ARM composition."""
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
from tests import test_sensor_bindings as bindings

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-sensors'


class SensorHardwareTrialTests(unittest.TestCase):
    def host_fixture(self, fixture, sources, cases, *, actual=False):
        cc = shutil.which('cc')
        self.assertTrue(cc, 'Host C compiler is required')
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-parent-') as directory:
            target = Path(directory) / 'test'
            subprocess.run([cc, '-std=c17', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                            '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            *(['-DAHV_SENSOR_POLL_HOST_TEST=1', '-DAHV_SENSOR_TRIAL_HOST_TEST=1']
                              if actual else []), '-I', str(SOURCE),
                            str(ROOT / 'tests' / fixture),
                            *(str(SOURCE / name) for name in sources), '-o', str(target)],
                           check=True, capture_output=True, text=True, timeout=30)
            for case in cases:
                with self.subTest(case=case):
                    result = subprocess.run([str(target), case], capture_output=True,
                                            text=True, timeout=10)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    marker = 'SYNTHETIC_SENSOR_HARDWARE_TRIAL_' + ('LIFECYCLE_' if actual else '') + 'PASS'
                    self.assertEqual(result.stdout.strip(), marker)

    def test_argument_order_stop_acknowledgement_and_dirty_cached_reports(self):
        self.host_fixture('sensor_hardware_trial_test.c', ('native_sensor_trial.c',),
                          ('abi', 'acknowledgement', 'dirty-cache'))

    def test_actual_finite_100_attempts_restore_fault_race_and_irq_mask(self):
        self.host_fixture('sensor_hardware_trial_lifecycle_test.c',
                          ('native_sensor_trial.c', 'trial_poll.c', 'sensor_poll_native.c',
                           'diagnostic_poll.c', 'mpu_diagnostic.c', 'a64_twi1.c', 'mpu6050.c'),
                          ('finite', 'fault', 'racing', 'log-stop', 'irq', 'foreign'), actual=True)

    def test_closed_arm_link_current_sensor_slot_and_explicit_bss(self):
        profile, _, read = bindings.SensorBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-parent-arm-') as directory:
            root = Path(directory)
            kernel = root / 'kernel';kernel.write_bytes(b'original synthetic fixture kernel')
            with patch('applehv.sensor_build.select_sensor_bindings', return_value=profile), \
                 patch('applehv.sensor_build._reader', return_value=read):
                build = build_sensor_candidate(kernel, root / 'poll', component='diagnostic-poll')
            extra = []
            for source in ('trial_poll.c', 'native_sensor_trial.c'):
                target = root / (source + '.o')
                subprocess.run(['clang', *build['flags'], '-c', str(SOURCE / source),
                                '-o', str(target)], check=True, capture_output=True, text=True)
                extra.append(target)
            module = root / 'sensor-parent.o'
            subprocess.run(['ld.lld', '-r', str(root / 'poll/sensor-diagnostic-poll.o'),
                            *map(str, extra), '-o', str(module)], check=True,
                           capture_output=True, text=True)
            undefined = subprocess.check_output(['llvm-nm', '--undefined-only', str(module)], text=True)
            self.assertEqual(undefined.strip(), '')
            record = link_flat(module, root / 'flat', 0xc0880000, 0xc0890000, 'ahv_hardware_trial_run')
            flat = Path(record['path']).read_bytes()
            self.assertEqual(len(flat), record['bytes'])
            self.assertEqual(hashlib.sha256(flat).hexdigest(), record['sha256'])
            self.assertEqual(zlib.crc32(flat), record['crc32'])
            self.assertLess(record['bytes'], 65536)
            self.assertEqual(record['symbols']['module_end'], 0xc0880000 + len(flat))
            for name in ('ahv_hardware_trial_run', 'ahv_sensor_hardware_trial_poll',
                         'ahv_hardware_trial_cleanup', 'ahv_hardware_trial_clean_status'):
                address = record['symbols'][name]
                self.assertFalse(address & 3)
                self.assertTrue(record['base'] <= address < record['base'] + len(flat))
            self.assertEqual(flat[-64:], bytes(64))
            with self.assertRaises(subprocess.CalledProcessError):
                link_flat(module, root / 'overflow', 0xc0880000, 0xc0881000, 'ahv_hardware_trial_run')
            self.assertFalse((root / 'overflow/module.bin').exists())


if __name__ == '__main__':
    unittest.main()
