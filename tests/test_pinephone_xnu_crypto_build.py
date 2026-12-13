"""Build acceptance for the relocatable original AES/KAT adapter."""
from pathlib import Path
import shutil
import tempfile
import unittest

from scripts.build_pinephone_xnu_crypto import build


TOOLS = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-readelf')
REQUIRED_EXPORTS = {'ahv_aes_cbc', 'ahv_aes_known_answer_test',
                    'ahv_aes_service_bootstrap_entry',
                    'ahv_aes_service_known_answer_test',
                    'ahv_aes_service_instance'}


class PinephoneXnuCryptoBuildTest(unittest.TestCase):
    def test_build_is_helper_free_relocatable_and_non_simd(self):
        if not all(shutil.which(program) for program in TOOLS):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            report = build(Path(temporary) / 'crypto')

        self.assertTrue(report['passed'], report)
        self.assertTrue(REQUIRED_EXPORTS.issubset(
            set(report['defined_global_symbols'])))
        self.assertEqual(report['unresolved_symbols'], [])
        self.assertTrue(report['relocatable_elf'])
        self.assertFalse(report['simd_instruction_found'])
        self.assertGreater(report['adapter_bytes'], 0)
        self.assertTrue(report['sources_stable'])
        self.assertEqual(report['target'], 'armv8a-none-eabi')
        self.assertEqual(report['c_instruction_set'], 'Thumb')
        self.assertEqual(report['float_abi'], 'soft')
        self.assertTrue(report['fixed_r9'])
        self.assertFalse(report['apple_code_executed'])
        self.assertFalse(report['xnu_integrated'])
        clang_commands = [command for command in report['commands']
                          if Path(command[0]).name == 'clang']
        self.assertTrue(clang_commands)
        for command in clang_commands:
            self.assertIn('-mfloat-abi=soft', command)
            self.assertIn('-mfpu=none', command)
            self.assertIn('-ffixed-r9', command)
        self.assertTrue(any(
            Path(command[0]).name == 'ld.lld' and '-r' in command
            for command in report['commands']))

    def test_build_refuses_to_overwrite_existing_evidence(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'crypto'
            out.mkdir()
            sentinel = out / 'preserve'
            sentinel.write_text('unchanged')
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual(sentinel.read_text(), 'unchanged')


if __name__ == '__main__':
    unittest.main()
