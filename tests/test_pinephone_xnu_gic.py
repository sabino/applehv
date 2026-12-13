"""Cross-build gate for the original named AArch32 GIC provider."""
from pathlib import Path
import shutil
import tempfile
import unittest

from scripts.build_pinephone_xnu_gic import build


class NativeGicProviderTests(unittest.TestCase):
    def test_unbound_source_build(self):
        if not all(shutil.which(tool) for tool in
                   ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump')):
            self.skipTest('AArch32 LLVM tools unavailable')
        with tempfile.TemporaryDirectory() as temp:
            report = build(Path(temp) / 'provider')
            self.assertTrue(report['passed'], report)
            self.assertEqual(report['unresolved_symbols'], [])
            self.assertFalse(report['simd_found'])
            self.assertFalse(report['xnu_integrated'])
            self.assertFalse(report['physical_executed'])

    def test_builder_preserves_existing_output(self):
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / 'provider'
            output.mkdir()
            sentinel = output / 'unchanged'
            sentinel.write_text('keep')
            with self.assertRaises(FileExistsError):
                build(output)
            self.assertEqual(sentinel.read_text(), 'keep')


if __name__ == '__main__':
    unittest.main()
