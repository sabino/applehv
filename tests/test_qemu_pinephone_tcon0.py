"""A64 TCON0 documented register slice and unsupported offset controls."""

import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
SPEC = importlib.util.spec_from_file_location(
    'qemu_pinephone_tcon0', ROOT / 'scripts/check_qemu_pinephone_tcon0.py')
PROBE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PROBE)


class QemuPinephoneTcon0Test(unittest.TestCase):
    def test_expected_states_and_incomplete_capture(self):
        response = ('0000000040090000: 0x00000000 0x00000000 '
                    '0x00000000 0x00000000\r\n'
                    '0000000040090010: 0xc0000001 0x0fff0fff '
                    '0x0fffffff 0x00000000\r\n'
                    '0000000040090020: 0xffffffff 0x80000006 '
                    '0x81000000 0x02cf059f\r\n'
                    '0000000040090030: 0x10010005 0x002f02cf '
                    '0x0000059f 0x1bc2000a\r\n'
                    '0000000040090040: 0x0bb80003 0x80000000 '
                    '0x304e4354\r\n')
        self.assertEqual(PROBE.parse_words(response, 19), PROBE.EXPECTED)
        with self.assertRaises(ValueError):
            PROBE.parse_words(response, 20)

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_tcon0.py'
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
