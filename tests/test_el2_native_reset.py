"""Real A53 instructions, synthetic qualifier inputs and independent RAM oracle."""
from pathlib import Path
import shutil
import tempfile
import unittest
from scripts.run_el2_native_reset_probe import run


class El2NativeResetTests(unittest.TestCase):
    @unittest.skipUnless(all(shutil.which(n) for n in
        ('clang','ld.lld','llvm-nm','llvm-objdump','qemu-system-aarch64','gdb')),
        'EL2 CPU fixture tools unavailable')
    def test_qualified_reset_and_rejected_calls_preserve_unrelated_mmio(self):
        with tempfile.TemporaryDirectory() as d:
            result=run(Path(d)/'probe')
            self.assertTrue(result['passed'])
            self.assertGreaterEqual(len(result['cases']),40)
            self.assertFalse(result['physical_execution'])
            self.assertFalse(result['firmware_called'])

    def test_existing_output_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaises(FileExistsError): run(Path(d))
