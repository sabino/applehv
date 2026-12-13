"""Freestanding build and artifact-preservation checks for the audio service."""
from pathlib import Path
import shutil
import tempfile
import unittest

from scripts.build_pinephone_xnu_audio import (
    EXPECTED_UNRESOLVED, REQUIRED_EXPORTS, build,
)


class NativeAudioServiceBuildTest(unittest.TestCase):
    def test_ioaudio2_entries_link_without_runtime_helpers(self):
        tools = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-readelf')
        if not all(shutil.which(tool) for tool in tools):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'audio'
            report = build(out)
            self.assertTrue(report['passed'], report)
            self.assertTrue((out / 'audio-service.o').is_file())
            self.assertEqual(set(report['unresolved_symbols']),
                             EXPECTED_UNRESOLVED)
            self.assertTrue(REQUIRED_EXPORTS <=
                            set(report['defined_global_symbols']))
            self.assertTrue(report['sources_stable'])
            self.assertTrue(report['relocatable_elf'])
            self.assertFalse(report['simd_instruction_found'])
            self.assertFalse(report['firmware_address_literal_found'])
            self.assertEqual(report['instruction_set'], 'Thumb')
            self.assertEqual(report['float_abi'], 'soft')
            self.assertTrue(report['fixed_r9'])
            self.assertFalse(report['apple_code_executed'])
            self.assertFalse(report['xnu_integrated'])
            self.assertFalse(report['physical_audio_output'])

    def test_refuses_existing_output_without_mutation(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'audio'
            out.mkdir()
            sentinel = out / 'report.json'
            sentinel.write_bytes(b'previous evidence\n')
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual(sentinel.read_bytes(), b'previous evidence\n')
            self.assertEqual(list(out.iterdir()), [sentinel])


if __name__ == '__main__':
    unittest.main()
