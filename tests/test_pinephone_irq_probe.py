"""Acceptance checks for the original EL1 timer/GIC diagnostic."""
import importlib.util
from pathlib import Path
import struct
import tempfile
import unittest


path = Path(__file__).resolve().parents[1] / 'scripts/run_pinephone_irq_probe.py'
spec = importlib.util.spec_from_file_location('pinephone_irq_probe', path)
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


class PinephoneIRQProbeTest(unittest.TestCase):
    def test_image_header_requires_full_payload(self):
        image = bytearray(80)
        struct.pack_into('<QQQ', image, 8, 0x80000, 80, 8)
        image[56:60] = b'ARM\x64'
        self.assertTrue(probe.image_valid(image))
        self.assertFalse(probe.image_valid(image[:60]))
        image[16] = 0
        self.assertFalse(probe.image_valid(image))

    def test_serial_requires_el1_and_real_timer_interrupt(self):
        valid = ('APPLEHV_PINEPHONE_IRQ_PROBE v1\n'
                 'EL=0x0000000000000004\nFDT=0x0000000044000000\n'
                 'GICD_TYPER=0x0000000000000008\n'
                 'CNTFRQ=0x0000000003b9aca0\n'
                 'IRQ_ID=0x000000000000001e\nEL1_TIMER_IRQ_PASS\n')
        self.assertTrue(probe.serial_valid(valid))
        self.assertFalse(probe.serial_valid(valid.replace('EL1_TIMER_IRQ_PASS\n', '')))
        self.assertFalse(probe.serial_valid(valid.replace('EL=0x0000000000000004',
                                                         'EL=0x0000000000000008')))
        self.assertFalse(probe.serial_valid(valid.replace('IRQ_ID=0x000000000000001e',
                                                         'IRQ_ID=0x000000000000001d')))
        self.assertFalse(probe.serial_valid(valid + 'IRQ_PROBE_TIMEOUT\n'))
        self.assertFalse(probe.serial_valid(valid.replace('0000000000000008',
                                                         '0000000000000000', 1)))

    def test_existing_evidence_is_not_overwritten(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'qemu').write_bytes(b'fixture')
            (root / 'dtb').write_bytes(b'fixture')
            out = root / 'existing'
            out.mkdir()
            with self.assertRaises(FileExistsError):
                probe.run(root / 'qemu', root / 'dtb', out)
            self.assertEqual(list(out.iterdir()), [])


if __name__ == '__main__':
    unittest.main()
