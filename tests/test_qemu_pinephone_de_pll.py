"""Focused checks for the source-backed A64 DE PLL guest probe."""

import importlib.util
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    'qemu_pinephone_de_pll', ROOT / 'scripts/check_qemu_pinephone_de_pll.py')
PROBE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PROBE)


class QemuPinephoneDePllTest(unittest.TestCase):
    def test_probe_words_include_lock_and_rejected_config_controls(self):
        text = ('0000000040090000: 0x03006207 0x81001701 '
                '0x91001701 0x01001701\r\n'
                '0000000040090010: 0x8100000f 0x504c4c44\r\n')
        self.assertEqual(PROBE.parse_words(text), PROBE.EXPECTED)
        self.assertNotEqual(PROBE.parse_words(text.replace('0x8100000f',
                                                           '0x9100000f')),
                            PROBE.EXPECTED)
        with self.assertRaises(ValueError):
            PROBE.parse_words(text.replace('0x504c4c44', ''))

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            with self.assertRaises(FileExistsError):
                PROBE.run(ROOT / 'scripts/check_qemu_pinephone_de_pll.py',
                          ROOT / 'scripts/check_qemu_pinephone_de_pll.py', output)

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


if __name__ == '__main__':
    unittest.main()
