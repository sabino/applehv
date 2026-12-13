"""Check the synthetic write probe's evidence and isolation rules."""
import hashlib
from pathlib import Path
import tempfile
import unittest

from scripts.run_pinephone_a32_mmc_persistence import (
    PATTERN, WRITE_OFFSET, WORK, expected_replacement_digest, run,
    valid_serial)


VERIFY = ("APPLEHV_PINEPHONE_A32_MMC0_VERIFY_PROBE v1\n"
          "MMC0_IRQ_ID=0x0000005c\n"
          "MMC0_COMMAND_STATUS=0x00000004\n"
          "MMC0_DATA_STATUS=0x0000000c\n")
WRITE = ("APPLEHV_PINEPHONE_A32_MMC0_WRITE_PROBE v1\n"
         "A32_MMC0_GPT_PASS\n"
         + ("MMC0_IRQ_ID=0x0000005c\n"
            "MMC0_COMMAND_STATUS=0x00000004\n") * 5
         + "MMC0_DATA_STATUS=0x0000000c\n" * 4
         + "MMC0_WRITE_STATUS=0x0000000c\n"
           "MMC0_WRITTEN_MISMATCH_WORDS=0x00000000\n"
           "MMC0_WRITE_READ_PASS\n")


class PinephoneMmcPersistenceTest(unittest.TestCase):
    def test_serial_requires_write_and_fresh_boot_evidence(self):
        before = (VERIFY + "MMC0_WRITTEN_MISMATCH_WORDS=0x00000080\n"
                  "MMC0_FAIL_PERSISTED\n")
        after = (VERIFY + "MMC0_WRITTEN_MISMATCH_WORDS=0x00000000\n"
                 "MMC0_PERSISTED_PASS\n")
        self.assertTrue(valid_serial('before', before))
        self.assertTrue(valid_serial('write', WRITE))
        self.assertTrue(valid_serial('after', after))
        self.assertFalse(valid_serial('before', after))
        self.assertFalse(valid_serial('after', before))
        self.assertFalse(valid_serial('before', before + 'MMC0_PERSISTED_PASS\n'))
        self.assertFalse(valid_serial('write', WRITE.replace(
            'MMC0_WRITE_STATUS=0x0000000c', 'MMC0_WRITE_STATUS=0x00000004')))
        self.assertFalse(valid_serial('write', WRITE.replace(
            'MMC0_IRQ_ID=0x0000005c', 'MMC0_IRQ_ID=0x0000001e', 1)))
        self.assertFalse(valid_serial('after', after + 'MMC0_FAIL_FAULT\n'))
        self.assertFalse(valid_serial('after', after +
                                      'MMC0_DATA_STATUS=0x00000004\n'))
        self.assertFalse(valid_serial('after', after +
                                      'MMC0_WRITTEN_MISMATCH_WORDS=0x00000001\n'))

    def test_short_card_is_rejected_without_hanging(self):
        with tempfile.TemporaryDirectory() as temporary:
            card = Path(temporary) / 'card'
            card.write_bytes(b'\0' * 512)
            with self.assertRaisesRegex(ValueError, 'ends before'):
                expected_replacement_digest(card)
            with card.open('r+b') as stream:
                stream.truncate(WRITE_OFFSET + 511)
            with self.assertRaisesRegex(ValueError, 'incomplete'):
                expected_replacement_digest(card)

    def test_expected_digest_replaces_only_one_sector(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temporary:
            card = Path(temporary) / 'card'
            card.write_bytes(b'\0' * (WRITE_OFFSET + 1024))
            expected = expected_replacement_digest(card)
            with card.open('r+b') as stream:
                stream.seek(WRITE_OFFSET)
                stream.write(PATTERN)
            self.assertEqual(hashlib.sha256(card.read_bytes()).hexdigest(),
                             expected)
            with card.open('r+b') as stream:
                stream.seek(0)
                stream.write(b'\1')
            self.assertNotEqual(hashlib.sha256(card.read_bytes()).hexdigest(),
                                expected)

    def test_existing_output_is_preserved(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temporary:
            base = Path(temporary)
            qemu, dtb, out = base / 'qemu', base / 'dtb', base / 'out'
            qemu.write_bytes(b'fake')
            dtb.write_bytes(b'fake')
            out.mkdir()
            (out / 'sentinel').write_text('keep')
            with self.assertRaises(FileExistsError):
                run(qemu, dtb, out)
            self.assertEqual((out / 'sentinel').read_text(), 'keep')


if __name__ == '__main__':
    unittest.main()
