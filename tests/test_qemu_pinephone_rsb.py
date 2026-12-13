"""A64 RSB identity path and failed regulator transfer controls."""

import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
SPEC = importlib.util.spec_from_file_location(
    'qemu_pinephone_rsb', ROOT / 'scripts/check_qemu_pinephone_rsb.py')
PROBE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PROBE)


class QemuPinephoneRsbTest(unittest.TestCase):
    def test_expected_states_and_incomplete_capture(self):
        response = ('0000000040090000: 0x00000000 0x00000000 '
                    '0x007c3e00 0x00000001\r\n'
                    '0000000040090010: 0x00000001 0x00000001 '
                    '0x00000051 0x00000001\r\n'
                    '0000000040090020: 0x00000000 0x5253424f\r\n')
        self.assertEqual(PROBE.parse_words(response, 10), PROBE.EXPECTED)
        with self.assertRaises(ValueError):
            PROBE.parse_words(response, 11)

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_rsb.py'
            with self.assertRaises(FileExistsError):
                PROBE.run(fixture, fixture, output)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_guest_positive_and_negative_both_security_views(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = PROBE.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'probe')
            self.assertTrue(result['passed'], result)
            self.assertEqual(len(result['modes']), 8)


if __name__ == '__main__':
    unittest.main()
