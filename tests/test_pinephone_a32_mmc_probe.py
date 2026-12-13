"""Acceptance checks for the original AArch32 MMC0 sector diagnostic."""
from pathlib import Path
import struct
import tempfile
import unittest
import zlib

from scripts.run_pinephone_a32_mmc_probe import (
    BLOCK_BYTES, CARD_LAST_LBA, WORK, run, serial_valid, synthetic_gpt)


HEADER_CRC = struct.unpack_from('<I', synthetic_gpt()[1], 16)[0]
GOOD = ("APPLEHV_PINEPHONE_A32_MMC0_PROBE v2\n"
        "CPSR=0x000001d3\nFDT=0x44000000\n"
        "MMU_SCTLR=0x00c50839\nMMC0_STATUS=0x00000100\n"
        "MMC0_RCA=0x45670000\nMMC0_IRQ_ID=0x0000005c\n"
        "MMC0_COMMAND_STATUS=0x00000004\n"
        "MMC0_FIRST=0x03020100\nMMC0_LAST=0xfffefdfc\n"
        "MMC0_MISMATCH_WORDS=0x00000000\n"
        "MMC0_DATA_STATUS=0x0000000c\nMMC0_SECTOR_PASS\n"
        "MMC0_IRQ_ID=0x0000005c\nMMC0_COMMAND_STATUS=0x00000004\n"
        "MMC0_DATA_STATUS=0x0000000c\n"
        f"GPT_HEADER_CRC=0x{HEADER_CRC:08x}\n"
        f"GPT_COMPUTED_CRC=0x{HEADER_CRC:08x}\n"
        "GPT_HEADER_VALID=0x00000001\n"
        "MMC0_IRQ_ID=0x0000005c\nMMC0_COMMAND_STATUS=0x00000004\n"
        "MMC0_DATA_STATUS=0x0000000c\n"
        "GPT_ENTRY_FIRST_LBA=0x00000800\n"
        "GPT_ENTRY_LAST_LBA=0x00000fff\n"
        "GPT_ENTRY_VALID=0x00000001\nA32_MMC0_GPT_PASS\n")


class PinephoneA32MMCProbeTest(unittest.TestCase):
    def test_complete_sector_and_irq_evidence_required(self):
        self.assertTrue(serial_valid(GOOD))
        broken = (GOOD.replace('MMC0_IRQ_ID=0x0000005c',
                               'MMC0_IRQ_ID=0x0000001e'),
                  GOOD.replace('MMC0_MISMATCH_WORDS=0x00000000',
                               'MMC0_MISMATCH_WORDS=0x00000001'),
                  GOOD.replace('MMC0_STATUS=0x00000100',
                               'MMC0_STATUS=0x00000000'),
                  GOOD.replace('MMC0_COMMAND_STATUS=0x00000004',
                               'MMC0_COMMAND_STATUS=0x00000002', 1),
                  GOOD.replace('MMC0_DATA_STATUS=0x0000000c',
                               'MMC0_DATA_STATUS=0x00000004', 1),
                  GOOD.replace('MMU_SCTLR=0x00c50839',
                               'MMU_SCTLR=0x00c50838'),
                  GOOD.replace('MMC0_FIRST=0x03020100',
                               'MMC0_FIRST=0x00000000'),
                  GOOD.replace('A32_MMC0_GPT_PASS', 'MMC0_FAIL_GPT_HEADER'),
                  GOOD.replace('GPT_COMPUTED_CRC=', 'GPT_WRONG_CRC='),
                  GOOD.replace('GPT_ENTRY_VALID=0x00000001',
                               'GPT_ENTRY_VALID=0x00000000'),
                  GOOD + 'MMC0_FAIL_DATA\n',
                  GOOD + 'MMC0_MISMATCH_WORDS=0x00000000\n',
                  GOOD.replace('A32_MMC0_GPT_PASS\n', ''))
        for output in broken:
            with self.subTest(output=output[-80:]):
                self.assertFalse(serial_valid(output))

    def test_synthetic_gpt_has_primary_backup_and_protective_mbr(self):
        mbr, primary, entries, backup, entries_crc = synthetic_gpt()
        self.assertEqual(mbr[510:512], b'\x55\xaa')
        self.assertEqual(mbr[450], 0xee)
        self.assertEqual(len(entries), 128 * 128)
        self.assertEqual(zlib.crc32(entries), entries_crc)
        for header, my, other, table in ((primary, 1, CARD_LAST_LBA, 2),
                                         (backup, CARD_LAST_LBA, 1,
                                          CARD_LAST_LBA - 32)):
            self.assertEqual(len(header), BLOCK_BYTES)
            self.assertEqual(header[:8], b'EFI PART')
            self.assertEqual(struct.unpack_from('<QQ', header, 24), (my, other))
            self.assertEqual(struct.unpack_from('<Q', header, 72)[0], table)
            self.assertEqual(struct.unpack_from('<I', header, 88)[0], entries_crc)
            copy = bytearray(header)
            recorded_crc = struct.unpack_from('<I', copy, 16)[0]
            struct.pack_into('<I', copy, 16, 0)
            self.assertEqual(zlib.crc32(copy[:92]), recorded_crc)

    def test_existing_work_output_is_preserved(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temporary:
            root = Path(temporary)
            qemu, dtb, out = root / 'qemu', root / 'dtb', root / 'out'
            qemu.write_bytes(b'fake')
            dtb.write_bytes(b'fake')
            out.mkdir()
            (out / 'sentinel').write_text('keep')
            with self.assertRaises(FileExistsError):
                run(qemu, dtb, out)
            self.assertEqual((out / 'sentinel').read_text(), 'keep')


if __name__ == '__main__':
    unittest.main()
