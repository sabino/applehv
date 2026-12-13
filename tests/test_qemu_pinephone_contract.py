"""Evidence and no-overwrite checks for the partial PinePhone CPU run."""
import importlib.util
from pathlib import Path
import tempfile
import unittest


path = Path(__file__).resolve().parents[1] / 'scripts/run_qemu_pinephone_contract.py'
spec = importlib.util.spec_from_file_location('qemu_pinephone_contract', path)
contract = importlib.util.module_from_spec(spec)
spec.loader.exec_module(contract)


class PinephoneContractTest(unittest.TestCase):
    def test_serial_requires_unique_board_el_and_completion(self):
        valid = ('APPLEHV_ARM64_BOOT_PROBE v1\nBOARD=PINEPHONE\n'
                 'CURRENT_EL=0x0000000000000008\nMIDR=0x00000000410fd034\n'
                 'MPIDR=0x0000000080000000\nFDT=0x0000000044000000\n'
                 'BOOT_PROBE_PASS\n')
        self.assertTrue(contract.serial_valid(valid))
        self.assertFalse(contract.serial_valid(valid.replace('BOARD=PINEPHONE\n', '')))
        self.assertFalse(contract.serial_valid(valid + 'BOARD=QEMU_VIRT\n'))
        self.assertFalse(contract.serial_valid(valid + 'CURRENT_EL=0x4\n'))
        self.assertFalse(contract.serial_valid(valid.replace('BOOT_PROBE_PASS\n', '')))

    def test_existing_output_is_refused_before_process_launch(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name in ('qemu', 'image', 'dtb'):
                (root / name).write_bytes(b'fixture')
            out = root / 'existing'
            out.mkdir()
            with self.assertRaises(FileExistsError):
                contract.run(root / 'qemu', root / 'image', root / 'dtb', out)
            self.assertEqual(list(out.iterdir()), [])


if __name__ == '__main__':
    unittest.main()
