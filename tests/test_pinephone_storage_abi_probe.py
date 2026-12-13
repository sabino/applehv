"""Validation tests for the synthetic legacy completion ABI probe."""
from pathlib import Path
import tempfile
import unittest

from scripts.run_pinephone_storage_abi_probe import WORK, run, serial_valid


PASS = """APPLEHV_PINEPHONE_STORAGE_ABI_PROBE v1
CPSR=0x000001d3
FDT=0x4f000000
MMU_SCTLR=0x00000001
MMIO_DESCRIPTOR=0x01c10416
BRIDGE_TARGET=0x11223344
BRIDGE_PARAMETER=0x55667788
BRIDGE_STATUS=0x89abcdef
BRIDGE_ACTUAL_LO=0x9abcdef0
BRIDGE_ACTUAL_HI=0x12345678
BRIDGE_R9=0x13579bdf
BRIDGE_VALUES_OK=0x00000001
BRIDGE_R9_PRESERVED=0x00000001
THUMB_TARGET=0x11223344
THUMB_PARAMETER=0x55667788
THUMB_STATUS=0x89abcdef
THUMB_ACTUAL_LO=0x9abcdef0
THUMB_ACTUAL_HI=0x12345678
THUMB_R9=0x0badc0de
THUMB_VALUES_OK=0x00000001
THUMB_R9_PRESERVED=0x00000001
NULL_ACTION_NOOP=0x00000001
EABI_DIRECT_ACTUAL_LO=0xdeadbeef
EABI_DIRECT_ACTUAL_HI=0x9abcdef0
EABI_NEGATIVE_MISMATCH=0x00000001
A32_STORAGE_ABI_PASS
"""


class PinephoneStorageAbiProbeTest(unittest.TestCase):
    def test_valid_serial_requires_each_observed_argument_and_control(self):
        self.assertTrue(serial_valid(PASS))
        self.assertFalse(serial_valid(PASS.replace(
            'BRIDGE_ACTUAL_HI=0x12345678', 'BRIDGE_ACTUAL_HI=0x00000000')))
        self.assertFalse(serial_valid(PASS + 'BRIDGE_ACTUAL_HI=0x00000000\n'))
        self.assertFalse(serial_valid(PASS.replace(
            'BRIDGE_R9_PRESERVED=0x00000001',
            'BRIDGE_R9_PRESERVED=0x00000000')))
        self.assertFalse(serial_valid(PASS.replace(
            'EABI_NEGATIVE_MISMATCH=0x00000001',
            'EABI_NEGATIVE_MISMATCH=0x00000000')))
        self.assertFalse(serial_valid(PASS + 'STORAGE_ABI_FAIL_FAULT\n'))

    def test_serial_rejects_missing_duplicate_or_wrong_success_marker(self):
        self.assertFalse(serial_valid(PASS.replace('FDT=0x4f000000\n', '')))
        self.assertFalse(serial_valid(PASS + 'A32_STORAGE_ABI_PASS\n'))
        self.assertFalse(serial_valid(PASS.replace(
            'A32_STORAGE_ABI_PASS', 'A32_STORAGE_ABI_FAILED')))

    def test_existing_output_is_preserved(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temporary:
            base = Path(temporary)
            qemu, dtb, out = base / 'qemu', base / 'dtb', base / 'evidence'
            qemu.write_bytes(b'fake executable')
            dtb.write_bytes(b'fake dtb')
            out.mkdir()
            sentinel = out / 'sentinel'
            sentinel.write_text('keep')
            with self.assertRaises(FileExistsError):
                run(qemu, dtb, out)
            self.assertEqual(sentinel.read_text(), 'keep')

    def test_evidence_path_must_be_under_ignored_work(self):
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            qemu, dtb, out = base / 'qemu', base / 'dtb', base / 'evidence'
            qemu.write_bytes(b'fake executable')
            dtb.write_bytes(b'fake dtb')
            with self.assertRaises(ValueError):
                run(qemu, dtb, out)
            self.assertFalse(out.exists())


if __name__ == '__main__':
    unittest.main()
