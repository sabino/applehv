"""Generic activation-patch cross-build and immutable-output contract."""
import shutil
import tempfile
from pathlib import Path
import unittest

from scripts.build_pinephone_activation_patch import build


@unittest.skipUnless(all(shutil.which(name) for name in ('clang', 'llvm-nm')),
                     'LLVM cross tools unavailable')
class ActivationPatchBuildTests(unittest.TestCase):
    def test_generic_transaction_contains_no_apple_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / 'build'
            result = build(output)
            self.assertTrue(result['passed'], result)
            self.assertFalse(result['apple_code_included'])
            self.assertFalse(result['apple_code_executed'])
            self.assertFalse(result['physical_pinephone_executed'])
            self.assertTrue(result['sources_stable'])
            self.assertIn('ahv_activation_patch_install',
                          result['exported_symbols'])
            original = (output / 'activation_patch.o').read_bytes()
            with self.assertRaises(FileExistsError):
                build(output)
            self.assertEqual((output / 'activation_patch.o').read_bytes(), original)
