"""A64 R_PRCM APB0 state and unsupported-register controls."""

import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
SPEC = importlib.util.spec_from_file_location(
    'qemu_pinephone_prcm', ROOT / 'scripts/check_qemu_pinephone_prcm.py')
PROBE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PROBE)


class QemuPinephonePrcmTest(unittest.TestCase):
    def test_gate_reset_controls(self):
        text = ('0000000040090000: 0x00000000 0x00000000 '
                '0x00000009 0x00000009\r\n'
                '0000000040090010: 0x00000008 0x00000001 '
                '0x00000008 0x5052434d\r\n')
        self.assertEqual(PROBE.parse_words(text), PROBE.EXPECTED)
        self.assertNotEqual(PROBE.parse_words(text.replace('0x00000008',
                                                           '0x00000009')),
                            PROBE.EXPECTED)
        with self.assertRaises(ValueError):
            PROBE.parse_words(text.replace('0x5052434d', ''))

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_prcm.py'
            with self.assertRaises(FileExistsError):
                PROBE.run(fixture, fixture, output)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_guest_in_both_security_views(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = PROBE.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'probe')
            self.assertTrue(result['passed'], result)
            self.assertEqual([tuple(mode['words']) for mode in result['modes']],
                             [PROBE.EXPECTED, PROBE.EXPECTED])
            self.assertTrue(all(mode['passed'] for mode in
                                result['negative_modes']), result)
            self.assertEqual([tuple(mode['words']) for mode in
                              result['negative_modes']],
                             [(0x42454652, 0, 0)] * 2)


if __name__ == '__main__':
    unittest.main()
