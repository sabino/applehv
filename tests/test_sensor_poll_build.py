"""Build the explicit native poll component from original synthetic guards."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from applehv.sensor_build import POLL_SOURCES, build_sensor_candidate
from tests import test_sensor_bindings as binding_fixtures


class SensorPollBuildTests(unittest.TestCase):
    def test_explicit_component_exports_abi_footprint_and_no_automatic_start(self):
        profile, _, read = binding_fixtures.SensorBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-native-poll-build-') as directory:
            root = Path(directory)
            kernel = root / 'kernel'
            kernel.write_bytes(b'original synthetic test-only kernel identity')
            # Production identity checks remain intact; this fixture substitutes
            # its original synthetic profile/read oracle only within this test.
            with patch('applehv.sensor_build.select_sensor_bindings', return_value=profile), \
                 patch('applehv.sensor_build._reader', return_value=read):
                report = build_sensor_candidate(kernel, root / 'output', component='diagnostic-poll')
            expected = {f'ahv_sensor_diag_{name}' for name in
                        ('open', 'probe', 'sample', 'report', 'cleanup')}
            expected |= {f'ahv_sensor_poll_{name}' for name in ('start', 'tick', 'stop', 'report')}
            self.assertEqual(set(report['exports']), expected)
            self.assertTrue(report['export_offsets_are_relocatable_not_runtime_addresses'])
            self.assertTrue(all(int(item['text_offset'], 16) % 4 == 0
                                for item in report['exports'].values()))
            self.assertEqual(report['poll_report_bytes'], 136)
            self.assertEqual(report['poll_report_diagnostic_offset'], 64)
            self.assertEqual(report['diagnostic_report_bytes'], 72)
            self.assertEqual(report['acceleration_bytes'], 24)
            self.assertEqual(report['acceleration_timestamp_offset'], 16)
            self.assertEqual(report['counter_hz'], 24000000)
            self.assertEqual(report['poll_period_ticks'], 2400000)
            self.assertTrue(report['continuous_sampling_requires_explicit_start'])
            self.assertTrue(report['parent_owns_callback_cancel_join'])
            for name in ('automatic_timer_created', 'automatic_reboot_enabled',
                         'runtime_watchdog_enabled', 'native_publication_enabled',
                         'hardware_executed', 'installed'):
                self.assertFalse(report[name])
            self.assertEqual(report['undefined_symbols'], [])
            self.assertEqual(POLL_SOURCES.count('sensor_mem.c'), 1)
            module = root / 'output/sensor-diagnostic-poll.o'
            self.assertEqual(report['module_bytes'], module.stat().st_size)
            size = report['module_sections']
            self.assertGreater(size['text_and_rodata_bytes'], 0)
            self.assertGreater(size['bss_bytes'], 0)
            self.assertEqual(size['allocated_bytes'], sum(size[key] for key in
                             ('text_and_rodata_bytes', 'data_bytes', 'bss_bytes')))
            self.assertIn('sensor_poll_native.c', report['sources'])
            self.assertIn('diagnostic_poll.h', report['sources'])
            # Exact outputs stay immutable; a second build never overwrites.
            with patch('applehv.sensor_build.select_sensor_bindings', return_value=profile), \
                 patch('applehv.sensor_build._reader', return_value=read):
                with self.assertRaises(FileExistsError):
                    build_sensor_candidate(kernel, root / 'output', component='diagnostic-poll')

    def test_counterfeit_identity_rejected_before_poll_candidate_creation(self):
        with tempfile.TemporaryDirectory(prefix='applehv-native-poll-identity-') as directory:
            root = Path(directory)
            kernel = root / 'kernel'
            kernel.write_bytes(b'original synthetic counterfeit')
            with self.assertRaises(ValueError):
                build_sensor_candidate(kernel, root / 'output', component='diagnostic-poll')
            self.assertFalse((root / 'output').exists())
