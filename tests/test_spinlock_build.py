"""Original atomic-helper cross-build and immutable-output contract."""
import shutil
import tempfile
from pathlib import Path
import unittest
from scripts.build_pinephone_spinlock import build


@unittest.skipUnless(all(shutil.which(n) for n in
                        ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump', 'llvm-objcopy')),
                     'LLVM cross tools unavailable')
class SpinlockBuildTests(unittest.TestCase):
    def test_original_atomic_helper_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'build'
            result = build(out)
            self.assertTrue(result['passed'], result)
            self.assertEqual(result['helper_bytes'], 44)
            self.assertFalse(result['apple_code_executed'])
            self.assertFalse(result['physical_pinephone_executed'])
            self.assertTrue(result['sources_stable'])
            self.assertIn('spinlock_launch.c', result['source_sha256'])
            self.assertIn('ahv_spinlock_launch_call', result['exported_symbols'])
            original = (out / 'spinlock.o').read_bytes()
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual((out / 'spinlock.o').read_bytes(), original)
