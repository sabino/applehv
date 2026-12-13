"""Bounded DSI configuration readback and fail-closed QEMU controls."""

from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import check_qemu_pinephone_dsi as probe  # noqa: E402


class QemuPinephoneDsiTest(unittest.TestCase):
    def test_record_and_missing_word(self):
        self.assertEqual(probe.EXPECTED[0:4], (0, 0, 1, 0x30000))
        self.assertEqual(probe.EXPECTED[10:12], (0x30001, 0))
        self.assertEqual(set(probe.NEGATIVE),
                         {'read', 'write', 'reserved', 'gated'})
        response = ''.join(f'0x{word:08x} ' for word in probe.EXPECTED)
        self.assertEqual(probe.parse_words(response, len(probe.EXPECTED)),
                         probe.EXPECTED)
        with self.assertRaises(ValueError):
            probe.parse_words(response[:-11], len(probe.EXPECTED))

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_dsi.py'
            with self.assertRaises(FileExistsError):
                probe.run(fixture, fixture, output)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_guest_positive_and_negative_both_security_views(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = probe.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'probe')
            self.assertTrue(result['passed'], result)
            self.assertEqual(len(result['modes']), 10)


if __name__ == '__main__':
    unittest.main()
