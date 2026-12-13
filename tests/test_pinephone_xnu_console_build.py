"""Build acceptance for the original freestanding console tee."""
from pathlib import Path
import shutil
import tempfile
import unittest

from scripts.build_pinephone_xnu_console import (
    EXPECTED_UNRESOLVED, REQUIRED_EXPORTS, build,
)


TOOLS = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-readelf')


class PinephoneXnuConsoleBuildTest(unittest.TestCase):
    def test_relocatable_thumb_object_has_only_external_binding(self):
        if not all(shutil.which(program) for program in TOOLS):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'console'
            report = build(out)
            self.assertTrue((out / 'console.o').is_file())
            self.assertTrue((out / 'report.json').is_file())

        self.assertTrue(report['passed'], report)
        self.assertTrue(REQUIRED_EXPORTS.issubset(
            set(report['defined_global_symbols'])))
        self.assertEqual(set(report['unresolved_symbols']),
                         EXPECTED_UNRESOLVED)
        self.assertTrue(report['relocatable_elf'])
        self.assertFalse(report['simd_instruction_found'])
        self.assertTrue(report['sources_stable'])
        self.assertGreater(report['object_bytes'], 0)
        self.assertEqual(report['target'], 'armv8a-none-eabi')
        self.assertEqual(report['cpu'], 'cortex-a53')
        self.assertEqual(report['instruction_set'], 'Thumb')
        self.assertEqual(report['float_abi'], 'soft')
        self.assertFalse(report['simd_enabled'])
        self.assertTrue(report['fixed_r9'])
        self.assertFalse(report['apple_code_executed'])
        self.assertFalse(report['xnu_integrated'])
        clang_commands = [command for command in report['commands']
                          if Path(command[0]).name == 'clang']
        self.assertEqual(len(clang_commands), 2)
        for command in clang_commands:
            self.assertIn('-mthumb', command)
            self.assertIn('-mfloat-abi=soft', command)
            self.assertIn('-mfpu=none', command)
            self.assertIn('-ffixed-r9', command)
        self.assertTrue(any(
            Path(command[0]).name == 'ld.lld' and '-r' in command
            for command in report['commands']))

    def test_refuses_to_overwrite_existing_evidence(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'console'
            out.mkdir()
            sentinel = out / 'preserve'
            sentinel.write_text('unchanged')
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual(sentinel.read_text(), 'unchanged')


if __name__ == '__main__':
    unittest.main()
