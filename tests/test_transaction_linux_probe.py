"""Cross-build original physical-CPU probes without claiming execution."""
import shutil
import tempfile
from pathlib import Path
import unittest

from scripts.build_transaction_linux_probe import build


@unittest.skipUnless(all(shutil.which(n) for n in ('clang', 'ld.lld', 'llvm-nm')),
                     'LLVM cross tools unavailable')
class TransactionLinuxProbeTest(unittest.TestCase):
    def test_static_aarch64_and_negative_control_are_distinct(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'probe'
            result = build(out)
            self.assertTrue(result['passed'], result)
            self.assertFalse(result['physical_executed'])
            self.assertFalse(result['native_xnu_vm_exercised'])
            self.assertTrue(result['sources_stable'])
            positive = (out / 'transaction-pass').read_bytes()
            negative = (out / 'transaction-negative').read_bytes()
            self.assertEqual(positive[:4], b'\x7fELF')
            self.assertEqual(positive[4:6], b'\x02\x01')
            self.assertEqual(int.from_bytes(positive[18:20], 'little'), 183)
            self.assertNotEqual(positive, negative)
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual((out / 'transaction-pass').read_bytes(), positive)
