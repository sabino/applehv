"""Evidence acceptance for the original AArch32 PinePhone IRQ diagnostic."""
import tempfile
from pathlib import Path
import unittest

from scripts.run_pinephone_a32_irq_probe import run, serial_valid


GOOD = ("APPLEHV_PINEPHONE_A32_IRQ_PROBE v3\n"
        "CPSR=0x000001d3\nFDT=0x44000000\n"
        "MMU_SCTLR=0x00c50839\nMMIO_DESCRIPTOR=0x01c10416\n"
        "GICD_TYPER=0x00000008\nCNTFRQ=0x03b9aca0\n"
        "TIMEBASE_START=0x00000000:0x00000100\n"
        "TIMEBASE_END=0x00000000:0x00001000\nA32_TIMEBASE_PASS\n"
        "TIMEBASE_IRQ=0x00000000:0x00141000\n"
        "IRQ_ID=0x0000001e\nA32_TIMER_IRQ_PASS\n")
FIQ_GOOD = (GOOD.replace('A32_IRQ_PROBE v3', 'A32_FIQ_PROBE v1')
            .replace('GICD_TYPER=0x00000008\n',
                     'GICD_TYPER=0x00000008\nGICC_CTLR=0x00000009\n')
            .replace('TIMEBASE_IRQ=', 'TIMEBASE_FIQ=')
            .replace('IRQ_ID=', 'FIQ_ID=')
            .replace('A32_TIMER_IRQ_PASS', 'A32_TIMER_FIQ_PASS'))


class PinephoneA32IRQProbeTest(unittest.TestCase):
    def test_serial_requires_32_bit_supervisor_and_timer_irq(self):
        self.assertTrue(serial_valid(GOOD))
        rollover = (GOOD.replace('TIMEBASE_START=0x00000000:0x00000100',
                                 'TIMEBASE_START=0x00000001:0xfffffff0')
                        .replace('TIMEBASE_END=0x00000000:0x00001000',
                                 'TIMEBASE_END=0x00000002:0x00000010')
                        .replace('TIMEBASE_IRQ=0x00000000:0x00141000',
                                 'TIMEBASE_IRQ=0x00000002:0x00141000'))
        self.assertTrue(serial_valid(rollover))
        for broken in (GOOD.replace('000001d3', '000001d2'),
                       GOOD.replace('0000001e', '0000001d'),
                       GOOD.replace('GICD_TYPER=0x00000008',
                                    'GICD_TYPER=0x00000000'),
                       GOOD.replace('MMU_SCTLR=0x00c50839',
                                    'MMU_SCTLR=0x00c50838'),
                       GOOD.replace('MMIO_DESCRIPTOR=0x01c10416',
                                    'MMIO_DESCRIPTOR=0x00000000'),
                       GOOD.replace('A32_TIMER_IRQ_PASS',
                                    'A32_IRQ_PROBE_FAIL_ID'),
                       GOOD.replace('TIMEBASE_END=0x00000000:0x00001000',
                                    'TIMEBASE_END=0x00000000:0x000000ff'),
                       GOOD.replace('TIMEBASE_IRQ=0x00000000:0x00141000',
                                    'TIMEBASE_IRQ=0x00000000:0x000000ff'),
                       GOOD.replace('A32_TIMEBASE_PASS',
                                    'A32_IRQ_PROBE_FAIL_TIMEBASE'),
                       GOOD.replace('TIMEBASE_START=0x00000000:0x00000100',
                                    'TIMEBASE_START=0x00000000:0x0000010'),
                       GOOD + 'TIMEBASE_IRQ=0x00000000:0x00141001\n',
                       GOOD + 'A32_TIMER_IRQ_PASS\n'):
            with self.subTest(broken=broken):
                self.assertFalse(serial_valid(broken))

    def test_existing_evidence_is_not_overwritten(self):
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp)
            qemu, dtb, out = (base / name for name in ('qemu', 'dtb', 'out'))
            qemu.write_bytes(b'not a qemu binary')
            dtb.write_bytes(b'not a dtb')
            out.mkdir()
            sentinel = out / 'marker'
            sentinel.write_text('preserve')
            with self.assertRaises(FileExistsError):
                run(qemu, dtb, out)
            self.assertEqual(sentinel.read_text(), 'preserve')

    def test_fiq_evidence_requires_group_zero_fiq_and_fiq_vector(self):
        self.assertTrue(serial_valid(FIQ_GOOD, 'fiq'))
        self.assertFalse(serial_valid(FIQ_GOOD, 'irq'))
        self.assertFalse(serial_valid(GOOD, 'fiq'))
        for broken in (FIQ_GOOD.replace('GICC_CTLR=0x00000009',
                                        'GICC_CTLR=0x00000001'),
                       FIQ_GOOD.replace('GICC_CTLR=0x00000009\n', ''),
                       FIQ_GOOD.replace('FIQ_ID=0x0000001e',
                                        'IRQ_ID=0x0000001e'),
                       FIQ_GOOD.replace('FIQ_ID=0x0000001e',
                                        'FIQ_ID=0x0000001d'),
                       FIQ_GOOD.replace('A32_TIMER_FIQ_PASS',
                                        'A32_FIQ_PROBE_FAULT'),
                       FIQ_GOOD.replace('TIMEBASE_FIQ=0x00000000:0x00141000',
                                        'TIMEBASE_FIQ=0x00000000:0x000000ff')):
            with self.subTest(broken=broken):
                self.assertFalse(serial_valid(broken, 'fiq'))

    def test_invalid_delivery_is_rejected(self):
        with self.assertRaises(ValueError):
            serial_valid(FIQ_GOOD, 'auto')


if __name__ == '__main__':
    unittest.main()
