"""Run SRAM C ownership guest probes in both PinePhone security views."""

from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'integrations/qemu-ios/tests'))
import check_sram_ctrl as probe  # noqa: E402


class QemuPinephoneSramCtrlTest(unittest.TestCase):
    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_owner_transitions_and_fail_closed_accesses(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = probe.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'sram-control')
            self.assertTrue(result['passed'], result)
            self.assertEqual(len(result['modes']), 12)
            self.assertFalse(result['sram_memory_remapping_modeled'])
            self.assertFalse(result['de_scanout_modeled'])


if __name__ == '__main__':
    unittest.main()
