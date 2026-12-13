"""Synthetic UART/card controls for the bounded native MMC evidence checker."""
from pathlib import Path
import struct
import tempfile
import unittest

from scripts.check_pinephone_xnu_mmc_evidence import CARD_BYTES, check, fnv1a32
from scripts.build_pinephone_hfs_card import gpt


BASE = [
    'AppleHV MMC: storage loaded=1 parent vt=1 name=2 lookup=3',
    'AppleHV MMC: meta registration=0 lookup=0x1234 expected=0x1234',
    'AppleHV MMC: controller ready RCA=45670000',
    'Registering: IOService:/AppleHVA64MMCBlockDevice',
    'AppleHV MMC: service registration requested',
    'IOBlockStorageDriver::start(AppleHVA64MMCBlockDevice) <1>',
]
POSITIVE = [
    'IOGUIDPartitionScheme::start(AppleHV A64 MMC0 fixture Media) <1>',
    'Registering: ../IOGUIDPartitionScheme/AppleHV synthetic@1',
    'Got boot device = IOService:/AppleHVA64MMCBlockDevice/'
    'IOBlockStorageDriver/AppleHV A64 MMC0 fixture Media/'
    'IOGUIDPartitionScheme/AppleHV synthetic@1',
]
NEGATIVE = [
    'IOGUIDPartitionScheme::probe fails',
    'IOFDiskPartitionScheme::start(AppleHV A64 MMC0 fixture Media) <1>',
    'Registering: ../IOFDiskPartitionScheme/Untitled 1@1',
    'Got boot device = IOService:/AppleHVA64MMCBlockDevice/'
    'IOBlockStorageDriver/AppleHV A64 MMC0 fixture Media/'
    'IOFDiskPartitionScheme/Untitled 1@1',
]
HFS = [
    'IOGUIDPartitionScheme::start(AppleHV A64 MMC0 fixture Media) <1>',
    'Registering: ../IOGUIDPartitionScheme/AppleHV HFS root@1',
    'Got boot device = IOService:/AppleHVA64MMCBlockDevice/'
    'IOBlockStorageDriver/AppleHV A64 MMC0 fixture Media/'
    'IOGUIDPartitionScheme/AppleHV HFS root@1',
    'BSD root: disk0s1, major 14, minor 1',
]
TRANSFER = [
    'AppleHV MMC: request block=0 count=1 length=512 direction=1',
    'AppleHV MMC: sector=0 status=c fnv=4d7705c5',
    'AppleHV MMC: descriptor copied=512 offset=0',
    'AppleHV MMC: completion=1 status=0 bytes=512 high=0',
]


class PinephoneXnuMmcEvidenceTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        root = Path(self.temporary.name)
        self.card = root / 'card.img'
        self.uart = root / 'uart.txt'
        with self.card.open('wb') as card:
            card.truncate(CARD_BYTES)

    def run_case(self, lines, expected='positive'):
        self.uart.write_text('\r'.join(lines) + '\r')
        return check(self.uart, self.card, expected)

    def hfs_case(self, capacity=None):
        mbr, primary, entries, backup, geometry = gpt(
            CARD_BYTES, 1024 * 1024, '0' * 64)
        header = bytearray(512)
        header[:2] = b'HX'
        struct.pack_into('>H', header, 2, 5)
        struct.pack_into('>II', header, 40, 4096, 256)
        with self.card.open('r+b') as card:
            card.seek(0)
            card.write(mbr)
            card.write(primary)
            card.write(entries)
            card.seek((geometry['card_last_lba'] - 32) * 512)
            card.write(entries)
            card.write(backup)
            card.seek((geometry['first_lba'] + 2) * 512)
            card.write(header)
        capacity = CARD_BYTES // 512 if capacity is None else capacity
        transfer = [
            f'AppleHV MMC: request block={geometry["first_lba"] + 2} '
            'count=1 length=512 direction=1',
            f'AppleHV MMC: sector={geometry["first_lba"] + 2} '
            f'status=c fnv={fnv1a32(header):x}',
            'AppleHV MMC: descriptor copied=512 offset=0',
            'AppleHV MMC: completion=1 status=0 bytes=512 high=0',
        ]
        lines = BASE + [f'AppleHV MMC: capacity blocks={capacity} '
                        f'expected={capacity}'] + transfer + HFS
        return lines

    def test_known_zero_sector_fnv(self):
        self.assertEqual(fnv1a32(bytes(512)), 0x4d7705c5)

    def test_positive_partition_and_complete_read(self):
        result = self.run_case(BASE + TRANSFER + POSITIVE)
        self.assertTrue(result['passed'], result)
        self.assertEqual(result['completed_reads'], 1)
        self.assertTrue(result['transfer_sequences_valid'])
        self.assertTrue(result['gpt_boot_device_seen'])
        self.assertTrue(result['boot_device_seen'])
        self.assertFalse(result['root_mount_verified'])
        self.assertFalse(result['userspace_boot_verified'])

    def test_invalid_gpt_allows_fdisk_boot_device(self):
        result = self.run_case(BASE + TRANSFER + NEGATIVE, 'invalid-gpt')
        self.assertTrue(result['passed'], result)
        self.assertFalse(result['gpt_started'])
        self.assertFalse(result['synthetic_partition_registered'])
        self.assertFalse(result['gpt_boot_device_seen'])
        self.assertTrue(result['boot_device_seen'])
        self.assertTrue(result['fdisk_fallback_boot_device_seen'])

    def test_partial_observation_is_not_a_negative_control(self):
        result = self.run_case(BASE + TRANSFER, 'invalid-gpt')
        self.assertFalse(result['passed'])
        self.assertIn('missing explicit GPT rejection', ' '.join(result['errors']))

    def test_checksum_mismatch_is_rejected(self):
        bad = TRANSFER.copy()
        bad[1] = bad[1].replace('4d7705c5', '4d7705c4')
        result = self.run_case(BASE + bad + POSITIVE)
        self.assertFalse(result['passed'])
        self.assertIn('sector FNV mismatch', ' '.join(result['errors']))

    def test_wrong_completion_is_rejected(self):
        bad = TRANSFER.copy()
        bad[3] = bad[3].replace('completion=1', 'completion=2')
        result = self.run_case(BASE + bad + POSITIVE)
        self.assertFalse(result['passed'])
        self.assertIn('completion ID', ' '.join(result['errors']))

    def test_duplicate_completion_is_rejected(self):
        result = self.run_case(BASE + TRANSFER + TRANSFER[-1:] + POSITIVE)
        self.assertFalse(result['passed'])
        self.assertIn('completion out of order', ' '.join(result['errors']))

    def test_wrong_sector_lba_is_rejected(self):
        bad = TRANSFER.copy()
        bad[1] = bad[1].replace('sector=0', 'sector=1')
        result = self.run_case(BASE + bad + POSITIVE)
        self.assertFalse(result['passed'])
        self.assertIn('sector LBA', ' '.join(result['errors']))

    def test_rejected_request_and_panic_are_rejected(self):
        result = self.run_case(BASE + TRANSFER + POSITIVE + [
            'AppleHV MMC: request rejected transfer-result=4',
            'panic(cpu 0 caller 0x1234): diagnostic failure',
        ])
        self.assertFalse(result['passed'])
        self.assertFalse(result['rejected_requests_absent'])
        self.assertFalse(result['panic_absent'])

    def test_oversize_uart_and_card_are_refused(self):
        self.uart.write_bytes(b'x' * (1024 * 1024 + 1))
        with self.assertRaisesRegex(ValueError, 'UART exceeds'):
            check(self.uart, self.card)
        self.uart.write_text('')
        self.card.write_bytes(b'')
        with self.assertRaisesRegex(ValueError, 'exactly 64 MiB'):
            check(self.uart, self.card)

    def test_hfs_probe_reports_header_read_without_mount_claim(self):
        result = self.run_case(self.hfs_case(), 'hfs-probe')
        self.assertTrue(result['passed'], result)
        self.assertTrue(result['capacity_matched'])
        self.assertTrue(result['hfs_card_valid'])
        self.assertEqual(result['hfs_header_lba'], 2050)
        self.assertEqual(result['hfs_volume_type'], 'HFSX')
        self.assertTrue(result['hfs_metadata_read_observed'])
        self.assertTrue(result['bsd_root_selected'])
        self.assertFalse(result['root_mount_verified'])
        self.assertFalse(result['userspace_boot_verified'])

    def test_hfs_capacity_mismatch_is_rejected(self):
        result = self.run_case(self.hfs_case(capacity=CARD_BYTES // 512 - 1),
                               'hfs-probe')
        self.assertFalse(result['passed'])
        self.assertFalse(result['capacity_matched'])

    def test_hfs_incomplete_descriptor_copy_is_rejected(self):
        lines = self.hfs_case()
        lines = [line.replace('descriptor copied=512', 'descriptor copied=511')
                 for line in lines]
        result = self.run_case(lines, 'hfs-probe')
        self.assertFalse(result['passed'])
        self.assertFalse(result['transfer_sequences_valid'])
        self.assertIn('descriptor copy mismatch', ' '.join(result['errors']))

    def test_hfs_probe_requires_completed_volume_header_read(self):
        lines = self.hfs_case()
        with self.card.open('rb') as card:
            first_sector = card.read(512)
            card.seek(2050 * 512)
            hfs_checksum = fnv1a32(card.read(512))
        lines = [line.replace('request block=2050', 'request block=0')
                 .replace('sector=2050', 'sector=0')
                 .replace(f'fnv={hfs_checksum:x}',
                          f'fnv={fnv1a32(first_sector):x}')
                 for line in lines]
        result = self.run_case(lines, 'hfs-probe')
        self.assertFalse(result['passed'])
        self.assertTrue(result['transfer_sequences_valid'])
        self.assertFalse(result['hfs_metadata_read_observed'])

    def test_hfs_malformed_card_header_is_rejected(self):
        lines = self.hfs_case()
        with self.card.open('r+b') as card:
            card.seek(512 + 16)
            card.write(bytes(4))
        result = self.run_case(lines, 'hfs-probe')
        self.assertFalse(result['passed'])
        self.assertFalse(result['hfs_card_valid'])
        self.assertIn('GPT header CRC mismatch', ' '.join(result['errors']))


if __name__ == '__main__':
    unittest.main()
