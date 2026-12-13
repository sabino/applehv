"""Offline GPT image layout tests using only synthetic filesystem fixtures."""
import hashlib
from pathlib import Path
import struct
import tempfile
import unittest
import uuid
import zlib

from scripts.build_pinephone_standalone_image import (
    APPLE_HFS_GUID, BOOTLOADER_CHECKSUM_STAMP, BOOTLOADER_OFFSET_BYTES,
    FIRST_PARTITION_LBA, GPT_ENTRY_BYTES, MICROSOFT_BASIC_DATA_GUID,
    SECTOR_BYTES, build, fat_bpb, make_gpt,
)
from scripts.build_pinephone_hfs_card import WORK


class PinephoneStandaloneImageTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(dir=WORK)
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.root_hfs = self.root / 'root.hfs'
        self.data_hfs = self.root / 'data.hfs'
        self.boot_fat = self.root / 'boot.fat'
        self.make_hfs(self.root_hfs, b'HX', 1024 * 1024)
        self.make_hfs(self.data_hfs, b'H+', 512 * 1024)
        self.make_fat(self.boot_fat, 512 * 1024)

    @staticmethod
    def make_hfs(path, signature, size):
        block_size = 512
        blocks = size // block_size
        data = bytearray(size)
        data[:64] = b'R' * 64
        header = memoryview(data)[1024:1536]
        header[:2] = signature
        struct.pack_into('>H', header, 2, 5 if signature == b'HX' else 4)
        struct.pack_into('>II', header, 40, block_size, blocks)
        data[-64:] = b'Z' * 64
        path.write_bytes(data)

    @staticmethod
    def make_fat(path, size):
        data = bytearray(size)
        data[0:3] = b'\xeb\x3c\x90'
        data[3:11] = b'AHVTEST '
        struct.pack_into('<H', data, 11, SECTOR_BYTES)
        data[13] = 1
        struct.pack_into('<H', data, 14, 1)
        data[16] = 2
        struct.pack_into('<H', data, 17, 512)
        struct.pack_into('<H', data, 19, size // SECTOR_BYTES)
        data[21] = 0xf8
        struct.pack_into('<H', data, 22, 3)
        # These extended BPB bytes are not FATSz32 for FAT12/16.
        data[36:40] = b'\x80\x29\x12\x34'
        data[510:512] = b'\x55\xaa'
        path.write_bytes(data)

    @staticmethod
    def make_bootloader(path, file_size=8192, declared_length=32):
        image = bytearray(file_size)
        image[:4] = b'\x00\x00\x00\xea'
        image[4:12] = b'eGON.BT0'
        struct.pack_into('<II', image, 12, BOOTLOADER_CHECKSUM_STAMP,
                         declared_length)
        words = struct.unpack_from('<' + 'I' * (declared_length // 4), image)
        checksum = sum(words) & 0xffffffff
        struct.pack_into('<I', image, 12, checksum)
        path.write_bytes(image)

    def test_partition_layout_has_root_data_boot_ordinals_and_spl_reserved_area(self):
        report = build(self.root_hfs, self.data_hfs, self.boot_fat,
                       self.root / 'image-a', card_bytes=64 * 1024 * 1024)
        self.assertTrue(report['passed'], report)
        self.assertFalse(report['bootloader_present'])
        self.assertEqual(report['status'], 'storage_layout_only')
        self.assertFalse(report['standalone_boot_claim'])
        self.assertFalse(report['apple_os_booted'])
        self.assertFalse(report['physical_device_written'])
        self.assertEqual(report['gpt']['primary_entries_lba'], 2)
        self.assertEqual(report['gpt']['first_usable_lba'], FIRST_PARTITION_LBA)
        parts = report['gpt']['partitions']
        self.assertEqual([p['role'] for p in parts], ['root', 'data', 'boot'])
        self.assertEqual([p['ordinal'] for p in parts], [1, 2, 3])
        self.assertEqual(parts[0]['first_lba'], FIRST_PARTITION_LBA)
        self.assertGreaterEqual(parts[1]['first_lba'], parts[0]['last_lba'] + 1)
        self.assertGreaterEqual(parts[2]['first_lba'], parts[1]['last_lba'] + 1)
        self.assertTrue(all(p['first_lba'] % 2048 == 0 for p in parts))

        card_path = self.root / 'image-a' / 'pinephone-standalone.img'
        with card_path.open('rb') as image:
            mbr = image.read(512)
            primary = image.read(512)
            entries = image.read(GPT_ENTRY_BYTES * 128)
            image.seek((report['gpt']['backup_entries_lba']) * SECTOR_BYTES)
            backup_entries = image.read(GPT_ENTRY_BYTES * 128)
            backup = image.read(512)
            for part, source in zip(parts, (self.root_hfs, self.data_hfs,
                                            self.boot_fat)):
                image.seek(part['byte_offset'])
                self.assertEqual(image.read(source.stat().st_size),
                                 source.read_bytes())
        self.assertEqual(mbr[510:512], b'\x55\xaa')
        self.assertEqual(mbr[450], 0xee)
        self.assertEqual(entries, backup_entries)
        self.assertEqual(entries[:16], APPLE_HFS_GUID.bytes_le)
        self.assertEqual(entries[GPT_ENTRY_BYTES:GPT_ENTRY_BYTES + 16],
                         APPLE_HFS_GUID.bytes_le)
        self.assertEqual(entries[2 * GPT_ENTRY_BYTES:2 * GPT_ENTRY_BYTES + 16],
                         MICROSOFT_BASIC_DATA_GUID.bytes_le)
        self.assertEqual(struct.unpack_from('<Q', entries,
                                            2 * GPT_ENTRY_BYTES + 48)[0], 4)
        self.assertEqual(struct.unpack_from('<Q', primary, 72)[0], 2)
        self.assertEqual(struct.unpack_from('<I', primary, 88)[0],
                         zlib.crc32(entries))
        self.assertEqual(struct.unpack_from('<Q', backup, 72)[0],
                         report['gpt']['backup_entries_lba'])
        self.assertEqual(report['inputs'][0]['gpt_ordinal'], 1)
        self.assertEqual(report['inputs'][1]['gpt_ordinal'], 2)
        self.assertEqual(report['inputs'][2]['gpt_ordinal'], 3)
        self.assertTrue(all(x['source_sha256_before'] ==
                            x['image_readback_sha256'] ==
                            x['source_sha256_after']
                            for x in report['inputs']))

    def test_optional_checked_egon_bootloader_is_placed_at_128k(self):
        bootloader = self.root / 'u-boot-spl.bin'
        self.make_bootloader(bootloader, file_size=8192)
        original_hash = hashlib.sha256(bootloader.read_bytes()).hexdigest()
        out = self.root / 'with-bootloader'
        report = build(self.root_hfs, self.data_hfs, self.boot_fat, out,
                       bootloader=bootloader, card_bytes=64 * 1024 * 1024)
        self.assertTrue(report['passed'], report)
        self.assertTrue(report['bootloader_present'])
        self.assertEqual(report['status'], 'boot_artifacts_present')
        self.assertFalse(report['standalone_boot_claim'])
        self.assertFalse(report['apple_os_booted'])
        self.assertEqual(report['bootloader']['offset_bytes'],
                         BOOTLOADER_OFFSET_BYTES)
        self.assertEqual(report['bootloader_input_sha256'], original_hash)
        self.assertEqual(report['bootloader_image_readback_sha256'], original_hash)
        with (out / 'pinephone-standalone.img').open('rb') as image:
            image.seek(BOOTLOADER_OFFSET_BYTES)
            self.assertEqual(image.read(bootloader.stat().st_size),
                             bootloader.read_bytes())
            image.seek(0)
            image.seek(16 * SECTOR_BYTES)
            gpt_area = image.read(16 * SECTOR_BYTES)
        self.assertNotEqual(gpt_area, bootloader.read_bytes())
        self.assertEqual(hashlib.sha256(bootloader.read_bytes()).hexdigest(),
                         original_hash)

    def test_images_are_deterministic_and_identical_inputs_are_preserved(self):
        one = build(self.root_hfs, self.data_hfs, self.boot_fat,
                    self.root / 'deterministic-a', card_bytes=64 * 1024 * 1024)
        two = build(self.root_hfs, self.data_hfs, self.boot_fat,
                    self.root / 'deterministic-b', card_bytes=64 * 1024 * 1024)
        self.assertTrue(one['passed'], one)
        self.assertTrue(two['passed'], two)
        self.assertEqual(one['card_sha256'], two['card_sha256'])
        self.assertEqual((self.root / 'deterministic-a' /
                          'pinephone-standalone.img').read_bytes(),
                         (self.root / 'deterministic-b' /
                          'pinephone-standalone.img').read_bytes())
        self.assertEqual(one['gpt']['disk_guid'], two['gpt']['disk_guid'])
        self.assertEqual(one['gpt']['partitions'], two['gpt']['partitions'])

    def test_rejects_bad_fat_geometry_and_bad_hfs_input(self):
        bad_fat = self.root / 'bad.fat'
        bad_fat.write_bytes(bytes(512))
        result = build(self.root_hfs, self.data_hfs, bad_fat,
                       self.root / 'bad-fat', card_bytes=64 * 1024 * 1024)
        self.assertFalse(result['passed'])
        self.assertIn('FAT boot sector signature', result['error'])
        self.assertFalse((self.root / 'bad-fat' /
                          'pinephone-standalone.img').exists())

        broken_root = self.root / 'bad-root.hfs'
        broken_root.write_bytes(bytes(4096))
        result = build(broken_root, self.data_hfs, self.boot_fat,
                       self.root / 'bad-root', card_bytes=64 * 1024 * 1024)
        self.assertFalse(result['passed'])
        self.assertIn('HFS+/HFSX volume header absent', result['error'])

    def test_rejects_bad_egon_signature_checksum_and_overlap(self):
        bootloader = self.root / 'bad-egon.bin'
        self.make_bootloader(bootloader)
        with bootloader.open('r+b') as image:
            image.seek(4)
            image.write(b'NOPE.BT0')
        result = build(self.root_hfs, self.data_hfs, self.boot_fat,
                       self.root / 'bad-magic', bootloader=bootloader,
                       card_bytes=64 * 1024 * 1024)
        self.assertFalse(result['passed'])
        self.assertIn('eGON.BT0 signature', result['error'])

        self.make_bootloader(bootloader)
        with bootloader.open('r+b') as image:
            image.seek(20)
            image.write(b'X')
        result = build(self.root_hfs, self.data_hfs, self.boot_fat,
                       self.root / 'bad-checksum', bootloader=bootloader,
                       card_bytes=64 * 1024 * 1024)
        self.assertFalse(result['passed'])
        self.assertIn('checksum mismatch', result['error'])

        too_big = self.root / 'too-big-spl.bin'
        max_len = FIRST_PARTITION_LBA * SECTOR_BYTES - BOOTLOADER_OFFSET_BYTES
        self.make_bootloader(too_big, file_size=max_len + 1)
        result = build(self.root_hfs, self.data_hfs, self.boot_fat,
                       self.root / 'overlap', bootloader=too_big,
                       card_bytes=64 * 1024 * 1024)
        self.assertFalse(result['passed'])
        self.assertIn('overlaps the first partition', result['error'])

    def test_explicit_capacity_must_fit_all_partitions(self):
        result = build(self.root_hfs, self.data_hfs, self.boot_fat,
                       self.root / 'too-small', card_bytes=64 * 1024 * 1024)
        self.assertTrue(result['passed'], result)
        too_big_volume = self.root / 'large-data.hfs'
        self.make_hfs(too_big_volume, b'H+', 64 * 1024 * 1024)
        rejected = build(self.root_hfs, too_big_volume, self.boot_fat,
                         self.root / 'does-not-fit', card_bytes=64 * 1024 * 1024)
        self.assertFalse(rejected['passed'])
        self.assertIn('too small for all partitions', rejected['error'])

    def test_gpt_accepts_exact_sector_aligned_card_capacity(self):
        volumes = [{'role': 'root', 'sha256': 'a' * 64,
                    'size_bytes': 512, 'type_guid': APPLE_HFS_GUID,
                    'gpt_name': 'root'}]
        _, _, _, _, geometry = make_gpt(96 * 1024 * 1024 + 512, volumes)
        self.assertEqual(geometry['card_last_lba'],
                         (96 * 1024 * 1024 + 512) // 512 - 1)
        with self.assertRaisesRegex(ValueError, 'at least 64 MiB'):
            make_gpt(32 * 1024 * 1024, volumes)

    def test_refuses_existing_output_directory_without_overwriting(self):
        out = self.root / 'existing'
        out.mkdir()
        sentinel = out / 'preserve.txt'
        sentinel.write_text('unchanged')
        with self.assertRaises(FileExistsError):
            build(self.root_hfs, self.data_hfs, self.boot_fat, out)
        self.assertEqual(sentinel.read_text(), 'unchanged')

    def test_rejects_symlinked_input_without_building_image(self):
        linked = self.root / 'root-link.hfs'
        linked.symlink_to(self.root_hfs)
        result = build(linked, self.data_hfs, self.boot_fat,
                       self.root / 'symlink-input',
                       card_bytes=64 * 1024 * 1024)
        self.assertFalse(result['passed'])
        self.assertIn('symlinked HFS input', result['error'])
        self.assertFalse((self.root / 'symlink-input' /
                          'pinephone-standalone.img').exists())

    def test_fat_validator_reports_volume_geometry(self):
        with self.boot_fat.open('rb') as image:
            geometry = fat_bpb(image, self.boot_fat.stat().st_size)
        self.assertEqual(geometry['bytes_per_sector'], 512)
        self.assertEqual(geometry['total_sectors'],
                         self.boot_fat.stat().st_size // 512)
        self.assertEqual(geometry['fat_variant'], 'FAT12')

    def test_fat16_uses_legacy_extended_bpb_bytes_not_fatsz32(self):
        fat16 = self.root / 'fat16.img'
        total_sectors = 5073
        data = bytearray(total_sectors * SECTOR_BYTES)
        data[0:3] = b'\xeb\x3c\x90'
        struct.pack_into('<H', data, 11, SECTOR_BYTES)
        data[13] = 1
        struct.pack_into('<H', data, 14, 1)
        data[16] = 2
        struct.pack_into('<H', data, 17, 512)
        struct.pack_into('<H', data, 22, 20)
        struct.pack_into('<I', data, 32, total_sectors)
        data[36:40] = b'\x80\x29\x12\x34'
        data[510:512] = b'\x55\xaa'
        fat16.write_bytes(data)
        with fat16.open('rb') as image:
            geometry = fat_bpb(image, fat16.stat().st_size)
        self.assertEqual(geometry['fat_variant'], 'FAT16')
        self.assertEqual(geometry['cluster_count'], 5000)


if __name__ == '__main__':
    unittest.main()
