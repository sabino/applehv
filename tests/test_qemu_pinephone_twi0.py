"""Exercise the A64 TWI0 address phase against the QEMU guest model."""

from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'integrations/qemu-ios/tests'))
import check_twi0 as probe  # noqa: E402


class QemuPinephoneTwi0Test(unittest.TestCase):
    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_empty_bus_and_rejected_transactions_in_both_security_views(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = probe.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'twi0')
            self.assertTrue(result['passed'], result)
            self.assertEqual(len(result['modes']), 18)
            self.assertTrue(result['no_goodix_target'])
            self.assertFalse(result['twi0_irq_mode_supported'])


if __name__ == '__main__':
    unittest.main()
