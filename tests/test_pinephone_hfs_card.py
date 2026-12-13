"""Synthetic raw HFS volume controls; no firmware image is required."""
import hashlib
from pathlib import Path
import struct
import tempfile
import unittest
import uuid
import zlib

from scripts.build_pinephone_hfs_card import (
    APPLE_HFS_GUID, ENTRY_SECTORS, FIRST_LBA, SECTOR_BYTES,
    SUPPORTED_CARD_BYTES, WORK, build, choose_card_bytes, gpt,
)


class PinephoneHfsCardTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(dir=WORK)
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.volume = self.root / 'synthetic.hfs'

    def make_volume(self, signature=b'H+', blocks=256, block_size=4096,
                    path=None):
        path = Path(path) if path is not None else self.volume
        with path.open('wb') as volume:
            volume.truncate(blocks * block_size)
            header = bytearray(512)
            header[:2] = signature
            struct.pack_into('>H', header, 2, 4 if signature == b'H+' else 5)
            struct.pack_into('>II', header, 40, block_size, blocks)
            volume.seek(1024)
            volume.write(header)
            volume.seek(blocks * block_size - 512)
            volume.write(b'Z' * 512)

    def test_hfsx_card_has_valid_primary_backup_gpt_and_exact_payload(self):
        self.make_volume(b'HX', blocks=512)
        original = hashlib.sha256(self.volume.read_bytes()).hexdigest()
        out = self.root / 'card-output'
        report = build(self.volume, out)
        self.assertTrue(report['passed'], report)
        self.assertTrue(report['input_preserved'])
        self.assertFalse(report['physical_device_written'])
        self.assertEqual(report['volume_type'], 'HFSX')
        self.assertEqual(report['first_lba'], 2048)
        self.assertEqual(report['last_lba'], 2048 + 4096 - 1)
        self.assertEqual(report['input_sha256_before'], original)
        self.assertEqual(report['input_sha256_after'], original)
        self.assertEqual(report['copied_volume_sha256'], original)
        self.assertEqual(hashlib.sha256(self.volume.read_bytes()).hexdigest(), original)
        self.assertEqual(report['card_bytes'], 64 * 1024 * 1024)
        card = out / 'synthetic-hfs-sd.img'
        self.assertEqual(card.stat().st_size, report['card_bytes'])
        self.assertTrue((out / 'report.json').is_file())
        self.assertFalse((out / '.synthetic-hfs-sd.img.tmp').exists())
        with card.open('rb') as image:
            mbr = image.read(512)
            self.assertEqual(mbr[450], 0xee)
            self.assertEqual(mbr[510:512], b'\x55\xaa')
            primary = image.read(512)
            entries = image.read(128 * 128)
            image.seek((report['card_last_lba'] - 32) * SECTOR_BYTES)
            backup_entries = image.read(128 * 128)
            backup = image.read(512)
            image.seek(FIRST_LBA * SECTOR_BYTES)
            payload = image.read(self.volume.stat().st_size)
        self.assertEqual(payload, self.volume.read_bytes())
        self.assertEqual(entries, backup_entries)
        self.assertEqual(uuid.UUID(bytes_le=entries[:16]), APPLE_HFS_GUID)
        self.assertEqual(struct.unpack_from('<QQ', entries, 32),
                         (report['first_lba'], report['last_lba']))
        for header, my_lba, other_lba, entries_lba in (
                (primary, 1, report['card_last_lba'], 2),
                (backup, report['card_last_lba'], 1,
                 report['card_last_lba'] - 32)):
            self.assertEqual(header[:8], b'EFI PART')
            self.assertEqual(struct.unpack_from('<QQ', header, 24),
                             (my_lba, other_lba))
            self.assertEqual(struct.unpack_from('<Q', header, 72)[0], entries_lba)
            self.assertEqual(struct.unpack_from('<I', header, 88)[0],
                             zlib.crc32(entries))
            checksum = struct.unpack_from('<I', header, 16)[0]
            mutable = bytearray(header)
            mutable[16:20] = bytes(4)
            self.assertEqual(zlib.crc32(mutable[:92]), checksum)

    def test_hfs_plus_volume_is_accepted(self):
        self.make_volume(b'H+')
        report = build(self.volume, self.root / 'hfs-plus')
        self.assertTrue(report['passed'], report)
        self.assertEqual(report['volume_type'], 'HFS+')

    def test_two_volumes_are_byte_preserved_in_distinct_gpt_partitions(self):
        self.make_volume(b'HX', blocks=512)
        data_volume = self.root / 'synthetic-data.hfs'
        self.make_volume(b'H+', blocks=768, block_size=2048, path=data_volume)
        root_bytes = self.volume.read_bytes()
        data_bytes = data_volume.read_bytes()
        root_hash = hashlib.sha256(root_bytes).hexdigest()
        data_hash = hashlib.sha256(data_bytes).hexdigest()
        out = self.root / 'two-volume-card'

        report = build(self.volume, out, data_volume=data_volume)

        self.assertTrue(report['passed'], report)
        self.assertEqual(report['input_sha256_before'], root_hash)
        self.assertEqual(report['input_sha256_after'], root_hash)
        self.assertEqual(report['copied_volume_sha256'], root_hash)
        self.assertEqual(report['data_input_sha256_before'], data_hash)
        self.assertEqual(report['data_input_sha256_after'], data_hash)
        self.assertEqual(report['copied_data_volume_sha256'], data_hash)
        self.assertEqual(report['data_volume_type'], 'HFS+')
        self.assertGreaterEqual(report['data_first_lba'],
                                report['last_lba'] + 1)
        self.assertEqual(report['data_first_lba'] % 2048, 0)
        self.assertEqual(self.volume.read_bytes(), root_bytes)
        self.assertEqual(data_volume.read_bytes(), data_bytes)

        card_path = out / 'synthetic-hfs-sd.img'
        with card_path.open('rb') as card:
            card.seek(512)
            primary = card.read(512)
            entries = card.read(128 * 128)
            card.seek((report['card_last_lba'] - 32) * SECTOR_BYTES)
            backup_entries = card.read(128 * 128)
            backup = card.read(512)
            card.seek(FIRST_LBA * SECTOR_BYTES)
            root_payload = card.read(len(root_bytes))
            card.seek(report['data_first_lba'] * SECTOR_BYTES)
            data_payload = card.read(len(data_bytes))
        self.assertEqual(root_payload, root_bytes)
        self.assertEqual(data_payload, data_bytes)
        self.assertEqual(entries, backup_entries)
        self.assertEqual(entries[:16], APPLE_HFS_GUID.bytes_le)
        self.assertEqual(entries[128:144], APPLE_HFS_GUID.bytes_le)
        self.assertEqual(struct.unpack_from('<QQ', entries, 32),
                         (report['first_lba'], report['last_lba']))
        self.assertEqual(struct.unpack_from('<QQ', entries, 128 + 32),
                         (report['data_first_lba'], report['data_last_lba']))
        self.assertEqual(entries[56:56 + len('AppleHV HFS root') * 2],
                         'AppleHV HFS root'.encode('utf-16le'))
        self.assertEqual(entries[128 + 56:128 + 56 + len('AppleHV HFS data') * 2],
                         'AppleHV HFS data'.encode('utf-16le'))
        self.assertEqual(struct.unpack_from('<I', primary, 88)[0],
                         zlib.crc32(entries))
        self.assertEqual(struct.unpack_from('<I', backup, 88)[0],
                         zlib.crc32(entries))

    def test_explicit_supported_card_capacity_and_fit_checks(self):
        self.make_volume()
        out = self.root / 'large-capacity-card'
        report = build(self.volume, out, card_bytes=512 * 1024 * 1024)
        self.assertTrue(report['passed'], report)
        self.assertEqual(report['card_bytes'], 512 * 1024 * 1024)
        self.assertEqual((out / 'synthetic-hfs-sd.img').stat().st_size,
                         512 * 1024 * 1024)

        # A volume exactly as large as the card cannot fit after GPT metadata
        # and the fixed 1 MiB partition start.
        too_large = self.root / 'too-large.hfs'
        self.make_volume(blocks=(64 * 1024 * 1024) // 512,
                         block_size=512, path=too_large)
        rejected = build(too_large, self.root / 'too-small-card',
                         card_bytes=64 * 1024 * 1024)
        self.assertFalse(rejected['passed'])
        self.assertIn('requested card size is too small', rejected['error'])
        self.assertFalse((self.root / 'too-small-card' /
                          'synthetic-hfs-sd.img').exists())

        unsupported = build(self.volume, self.root / 'unsupported-capacity',
                            card_bytes=96 * 1024 * 1024)
        self.assertFalse(unsupported['passed'])
        self.assertIn('power of two from 64 MiB to 1 GiB', unsupported['error'])

    def test_gpt_helper_keeps_single_volume_call_and_accepts_second_entry(self):
        single = gpt(64 * 1024 * 1024, 1024 * 1024, 'a' * 64)
        self.assertEqual(single[4]['data_first_lba'], None)
        self.assertEqual(single[4]['partition_guid'],
                         '5f074700-478f-5297-8e62-29c02fcc52bd')
        self.assertEqual(hashlib.sha256(b''.join(single[:4])).hexdigest(),
                         'd1ba9f67322a2cef297f582a90eabed5a85efda61b25b813de5d259ea700bc8a')
        dual = gpt(64 * 1024 * 1024, 1024 * 1024, 'a' * 64,
                   2 * 1024 * 1024, 'b' * 64)
        self.assertEqual(dual[4]['data_volume_bytes'], 2 * 1024 * 1024)
        self.assertNotEqual(dual[4]['partition_guid'],
                            dual[4]['data_partition_guid'])

    def test_all_original_power_of_two_capacities_remain_available(self):
        expected = tuple(64 * 1024 * 1024 * (2 ** exponent)
                         for exponent in range(5))
        self.assertEqual(SUPPORTED_CARD_BYTES, expected)
        for capacity in expected:
            self.assertEqual(choose_card_bytes(2048, capacity), capacity)
            maximum_last_lba = (capacity // SECTOR_BYTES -
                                ENTRY_SECTORS - 2)
            self.assertEqual(choose_card_bytes(maximum_last_lba), capacity)

    def test_rejects_udif_like_or_truncated_volume(self):
        self.make_volume()
        with self.volume.open('r+b') as volume:
            volume.seek(1024)
            volume.write(b'UDIF')
        result = build(self.volume, self.root / 'bad-header')
        self.assertFalse(result['passed'])
        self.assertFalse((self.root / 'bad-header' / 'synthetic-hfs-sd.img').exists())
        self.make_volume()
        with self.volume.open('r+b') as volume:
            volume.truncate(self.volume.stat().st_size - 512)
        result = build(self.volume, self.root / 'truncated')
        self.assertFalse(result['passed'])
        self.assertIn('does not equal file size', result['error'])
        self.make_volume()
        with self.volume.open('ab') as volume:
            volume.write(b'koly' + bytes(508))
        result = build(self.volume, self.root / 'trailing-udif')
        self.assertFalse(result['passed'])
        self.assertIn('does not equal file size', result['error'])

    def test_rejects_volume_that_needs_more_than_one_gib_card(self):
        self.make_volume()
        with self.volume.open('r+b') as volume:
            volume.truncate(1024 * 1024 * 1024)
            volume.seek(1024 + 44)
            volume.write(struct.pack('>I', 1024 * 1024 * 1024 // 4096))
        result = build(self.volume, self.root / 'oversize')
        self.assertFalse(result['passed'])
        self.assertIn('1 GiB SDSC', result['error'])

    def test_refuses_existing_output_and_symlink_destination(self):
        self.make_volume()
        out = self.root / 'existing'
        out.mkdir()
        sentinel = out / 'keep'
        sentinel.write_text('unchanged')
        with self.assertRaises(FileExistsError):
            build(self.volume, out)
        self.assertEqual(sentinel.read_text(), 'unchanged')
        link = self.root / 'link'
        link.symlink_to(out, target_is_directory=True)
        with self.assertRaises(ValueError):
            build(self.volume, link)
        self.assertEqual(sentinel.read_text(), 'unchanged')
        parent_link = self.root / 'parent-link'
        parent_link.symlink_to(out, target_is_directory=True)
        with self.assertRaisesRegex(ValueError, 'symlinked output parent'):
            build(self.volume, parent_link / 'new-card')
        self.assertFalse((out / 'new-card').exists())


if __name__ == '__main__':
    unittest.main()
