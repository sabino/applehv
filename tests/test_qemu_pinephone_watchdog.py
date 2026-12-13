"""A64 WDOG0 reset and configuration-only control."""

from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import check_qemu_pinephone_watchdog as watchdog  # noqa: E402


class QemuPinephoneWatchdogTest(unittest.TestCase):
    def test_guest_requires_enable_after_whole_system_config(self):
        control = watchdog.guest_source(False)
        reset = watchdog.guest_source(True)
        self.assertIn('0x01c20cb4', control)
        self.assertNotIn('str w1, [x0, #4]', control)
        self.assertIn('str w1, [x0, #4]', reset)

    def test_output_directory_must_be_new(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'existing'
            output.mkdir()
            with self.assertRaises(FileExistsError):
                watchdog.run(Path(__file__), Path(__file__), output)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_guest_reset_and_control(self):
        with tempfile.TemporaryDirectory() as directory:
            result = watchdog.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(directory) / 'watchdog')
            self.assertTrue(result['passed'], result)
            self.assertTrue(result['control']['timed_out'])
            self.assertFalse(result['reset']['timed_out'])


if __name__ == '__main__':
    unittest.main()
