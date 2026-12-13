"""Guest controls for the focused A64 PH4/PH11 PIO model."""

from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import check_qemu_pinephone_ph_gpio as probe  # noqa: E402


class QemuPinephonePhGpioTest(unittest.TestCase):
    def test_guest_contract_and_negative_controls(self):
        self.assertEqual(probe.PIO, 0x01c20800)
        self.assertEqual(probe.EXPECTED[:5],
                         (0x77777777, 0x00007777, 0,
                          0x00001777, 0x77707777))
        self.assertEqual(probe.EXPECTED[5:7], (0x800, 0x800))
        self.assertEqual(probe.EXPECTED[8:11],
                         (0x810, probe.READY_LOW, 0x800))
        self.assertEqual(set(probe.NEGATIVE),
                         {'read', 'write', 'other-pin',
                          'bad-ph4-mode', 'bad-ph11-mode',
                          'other-pb-pin', 'other-pd-pin'})
        self.assertIn('ph4-input-high',
                      Path(ROOT / 'vendor/qemu-ios/hw/arm/virt.c').read_text())

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_ph_gpio.py'
            with self.assertRaises(FileExistsError):
                probe.run(fixture, fixture, output)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_guest_secure_and_nonsecure(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = probe.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'probe')
            self.assertTrue(result['passed'], result)
            self.assertEqual(len(result['modes']), 16)


if __name__ == '__main__':
    unittest.main()
