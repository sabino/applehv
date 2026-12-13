"""Freestanding build and artifact-preservation checks for the display service."""
from pathlib import Path
import shutil
import tempfile
import unittest

from scripts.build_pinephone_xnu_display import (
    EXPECTED_UNRESOLVED, REQUIRED_EXPORTS, build,
)


class NativeDisplayServiceBuildTest(unittest.TestCase):
    def test_exact_profiles_link_shared_code_with_complete_bindings(self):
        tools = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-readelf')
        if not all(shutil.which(tool) for tool in tools):
            self.skipTest('AArch32 LLVM build tools unavailable')
        profiles = (
            ('4A102', '82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f'),
            ('7E18', 'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9'),
        )
        with tempfile.TemporaryDirectory() as temporary:
            for name, digest in profiles:
                with self.subTest(build=name):
                    report = build(Path(temporary) / name, digest, name)
                    self.assertTrue(report['passed'], report)
                    self.assertEqual(report['binding_build'], name)
                    self.assertEqual(report['kernel_sha256'], digest)
                    self.assertEqual(report['unresolved_symbols'], [])
                    self.assertFalse(report['simd_instruction_found'])
                    self.assertTrue(report['sources_stable'])

    def test_mismatched_kernel_is_rejected_before_output_creation(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'display'
            with self.assertRaises(ValueError):
                build(out, '0' * 64, '7E18')
            self.assertFalse(out.exists())
            with self.assertRaises(ValueError):
                build(out, build_name='7E18')
            self.assertFalse(out.exists())

    def test_legacy_entries_link_without_runtime_helpers(self):
        tools = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-readelf')
        if not all(shutil.which(tool) for tool in tools):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'display'
            report = build(out)
            self.assertTrue(report['passed'], report)
            self.assertTrue((out / 'display-service.o').is_file())
            self.assertEqual(set(report['unresolved_symbols']), EXPECTED_UNRESOLVED)
            self.assertTrue(REQUIRED_EXPORTS <= set(report['defined_global_symbols']))
            self.assertTrue(report['sources_stable'])
            self.assertTrue(report['relocatable_elf'])
            self.assertFalse(report['simd_instruction_found'])
            self.assertEqual(report['instruction_set'], 'Thumb')
            self.assertEqual(report['float_abi'], 'soft')
            self.assertTrue(report['fixed_r9'])
            self.assertFalse(report['apple_code_executed'])
            self.assertFalse(report['xnu_integrated'])

    def test_refuses_existing_output_without_mutation(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'display'
            out.mkdir()
            sentinel = out / 'report.json'
            sentinel.write_bytes(b'previous evidence\n')
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual(sentinel.read_bytes(), b'previous evidence\n')
            self.assertEqual(list(out.iterdir()), [sentinel])
