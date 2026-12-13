"""Build acceptance for the original freestanding PinePhone MMC nub."""
from pathlib import Path
import shutil
import tempfile
import unittest

from scripts.build_pinephone_xnu_mmc import REQUIRED_EXPORTS, build


class PinephoneXnuMmcTest(unittest.TestCase):
    def test_relocatable_self_contained_adapter(self):
        programs = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump',
                    'llvm-readelf')
        if not all(shutil.which(program) for program in programs):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            report = build(Path(temporary) / 'mmc')
            self.assertTrue((Path(temporary) / 'mmc' / 'report.json').is_file())
            self.assertTrue((Path(temporary) / 'mmc' / 'mmc.o').is_file())
        self.assertTrue(report['passed'], report)
        self.assertTrue(REQUIRED_EXPORTS <= set(report['defined_global_symbols']))
        self.assertIn('ahv_emmc_board_prepare', report['defined_global_symbols'])
        self.assertIn('ahv_emmc_init_read_only', report['defined_global_symbols'])
        self.assertIn('ahv_emmc_read_user_sector', report['defined_global_symbols'])
        self.assertIn('ahv_emmc_arm_user_writes', report['defined_global_symbols'])
        self.assertIn('ahv_emmc_write_user_sector', report['defined_global_symbols'])
        self.assertIn('ahv_storage_order_sync', report['defined_global_symbols'])
        self.assertEqual(report['unresolved_symbols'], [])
        self.assertTrue(report['relocatable_elf'])
        self.assertFalse(report['simd_instruction_found'])
        self.assertTrue(report['sources_stable'])
        self.assertGreater(report['adapter_bytes'], 0)
        self.assertEqual(report['c_instruction_set'], 'Thumb')
        self.assertEqual(report['completion_instruction_set'], 'ARM')
        self.assertEqual(report['float_abi'], 'soft')
        self.assertTrue(report['fixed_r9'])
        self.assertTrue(report['trace_transfers'])
        self.assertFalse(report['apple_code_executed'])
        self.assertFalse(report['xnu_integrated'])

    def test_quiet_adapter_omits_routine_logs_and_keeps_errors(self):
        programs = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump',
                    'llvm-readelf')
        if not all(shutil.which(program) for program in programs):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'quiet'
            report = build(out, quiet_transfers=True)
            binary = (out / 'mmc.o').read_bytes()
        self.assertTrue(report['passed'], report)
        self.assertFalse(report['trace_transfers'])
        self.assertIn('-DAHV_MMC_TRACE_TRANSFERS=0',
                      next(command for command in report['commands']
                           if any(str(part).endswith('/nub.c') for part in command)))
        for routine in (b'AppleHV MMC: request block=',
                        b'AppleHV MMC: sector=',
                        b'AppleHV MMC2: sector=',
                        b'AppleHV MMC2: write sector=',
                        b'AppleHV MMC: write sector=',
                        b'AppleHV MMC: descriptor copied=',
                        b'AppleHV MMC: descriptor read=',
                        b'AppleHV MMC: queued depth='):
            self.assertNotIn(routine, binary)
        for retained in (b'AppleHV MMC: request failed r=',
                         b'pc=%x first=%u limit=%u',
                         b'words=%u fifo=%u data=%u busy=%u st=%x',
                         b'AppleHV MMC: sync failed reason=',
                         b'AppleHV MMC: invalid transfer completion count=',
                         b'AHV: queue waiting',
                         b'AppleHV MMC: queue waited',
                         b'AppleHV MMC: overflow used=',
                         b'AHV MMC: overflow OOM',
                         b'AppleHV MMC: completion=',
                         b'AppleHV MMC: capacity blocks=',
                         b'AppleHV MMC: service registration requested'):
            self.assertIn(retained, binary)

    def test_refuses_to_overwrite_evidence(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'mmc'
            out.mkdir()
            sentinel = out / 'preserve'
            sentinel.write_text('unchanged')
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual(sentinel.read_text(), 'unchanged')


if __name__ == '__main__':
    unittest.main()
