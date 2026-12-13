"""Focused checks for the A64-unmapped PinePhone physical hole."""

from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import check_qemu_pinephone_unmapped as probe  # noqa: E402


class QemuPinephoneUnmappedTest(unittest.TestCase):
    def test_guest_sources_cover_boundaries_and_legacy_interrupts(self):
        self.assertEqual(set(probe.NEGATIVE),
                         {'lower', 'vic', 'edgeic', 'upper'})
        self.assertEqual(probe.NEGATIVE['edgeic'], (0x02a02000, 'write'))
        self.assertIn('0x01c81004', probe.source_for(None))
        self.assertIn('0x04000000', probe.source_for(None))
        for mode, (address, _) in probe.NEGATIVE.items():
            self.assertIn(f'0x{address:08x}', probe.source_for(mode))

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_unmapped.py'
            with self.assertRaises(FileExistsError):
                probe.run(fixture, fixture, output)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_guest_both_security_views(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = probe.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'probe')
            self.assertTrue(result['passed'], result)
            self.assertEqual(len(result['modes']), 10)


if __name__ == '__main__':
    unittest.main()
