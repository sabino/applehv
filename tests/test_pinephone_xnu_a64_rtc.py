"""Build acceptance for the freestanding PinePhone A64 RTC adapter."""
from pathlib import Path
import shutil
import tempfile
import unittest

from scripts.build_pinephone_xnu_a64_rtc import build


class PinephoneXnuA64RtcTest(unittest.TestCase):
    def test_build_has_only_self_contained_non_simd_api(self):
        programs = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump')
        if not all(shutil.which(program) for program in programs):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            report = build(Path(temporary) / 'rtc')
        self.assertTrue(report['passed'], report)
        self.assertEqual(report['unresolved_symbols'], [])
        self.assertFalse(report['simd_instruction_found'])
        self.assertEqual(set(report['defined_global_symbols']), {
            'a64_rtc_map_device', 'a64_rtc_decode_utc', 'a64_rtc_read_utc',
            'a64_xnu_rtc_bootstrap', 'a64_xnu_rtc_get_seconds',
        })
        self.assertGreater(report['adapter_bytes'], 0)
        self.assertEqual(report['instruction_set'], 'Thumb')
        self.assertEqual(report['float_abi'], 'soft')
        self.assertTrue(report['fixed_r9'])
        self.assertFalse(report['apple_code_executed'])
        self.assertFalse(report['xnu_integrated'])

    def test_build_refuses_to_overwrite_evidence(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'rtc'
            out.mkdir()
            sentinel = out / 'preserve'
            sentinel.write_text('unchanged')
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual(sentinel.read_text(), 'unchanged')


if __name__ == '__main__':
    unittest.main()
