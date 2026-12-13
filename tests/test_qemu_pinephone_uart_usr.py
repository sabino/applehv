"""A64 UART_USR positive, negative and guest execution checks."""

import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
SPEC = importlib.util.spec_from_file_location(
    'qemu_pinephone_uart_usr', ROOT / 'scripts/check_qemu_pinephone_uart_usr.py')
PROBE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PROBE)


class QemuPinephoneUartUsrTest(unittest.TestCase):
    def test_status_and_transmit_controls(self):
        good = (6, 6, 0x60, 6, 0x60, PROBE.MARKER)
        self.assertTrue(PROBE.validate(good, b'U'))
        self.assertFalse(PROBE.validate((7, *good[1:]), b'U'))
        self.assertFalse(PROBE.validate(good, b''))
        self.assertFalse(PROBE.validate(good[:3], b'U'))

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_uart_usr.py'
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
            self.assertEqual([mode['serial'] for mode in result['modes']],
                             ['U', 'U'])


if __name__ == '__main__':
    unittest.main()
