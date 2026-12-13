#!/usr/bin/env python3
"""Build an offline GPT image from original raw HFS and FAT volume images.

The output is a fresh regular file under work/. It does not write a block
device, install a bootloader, or claim that the staged files boot XNU.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import stat
import struct
import sys
import uuid
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import build_pinephone_hfs_card as hfs


SECTOR_BYTES = hfs.SECTOR_BYTES
FIRST_PARTITION_LBA = hfs.FIRST_LBA
GPT_ENTRY_COUNT = hfs.ENTRY_COUNT
GPT_ENTRY_BYTES = hfs.ENTRY_BYTES
GPT_ENTRY_SECTORS = hfs.ENTRY_SECTORS
PARTITION_ALIGNMENT_SECTORS = hfs.PARTITION_ALIGNMENT_SECTORS
BOOTLOADER_OFFSET_BYTES = 128 * 1024
BOOTLOADER_CHECKSUM_STAMP = 0x5F0A6C39
BOOTLOADER_MAGIC = b'eGON.BT0'
APPLE_HFS_GUID = hfs.APPLE_HFS_GUID
MICROSOFT_BASIC_DATA_GUID = uuid.UUID(
    'EBD0A0A2-B9E5-4433-87C0-68B6B72699C7')
COPY_BYTES = 1024 * 1024


def align_up(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def inspect_regular(path):
    original = Path(path)
    if original.is_symlink():
        raise ValueError(f'symlinked input is forbidden: {path}')
    resolved = original.resolve(strict=True)
    fd = os.open(resolved, os.O_RDONLY | os.O_NOFOLLOW)
    handle = os.fdopen(fd, 'rb')
    try:
        source_stat = os.fstat(handle.fileno())
        if not stat.S_ISREG(source_stat.st_mode):
            raise ValueError(f'input must be a regular file: {path}')
        digest = hfs.sha256_stream(handle, source_stat.st_size)
        return resolved, handle, source_stat, source_stat.st_size, digest
    except Exception:
        handle.close()
        raise


def fat_bpb(handle, size):
    if size < SECTOR_BYTES or size % SECTOR_BYTES:
        raise ValueError('FAT image must be at least one sector and sector aligned')
    handle.seek(0)
    boot = handle.read(SECTOR_BYTES)
    if len(boot) != SECTOR_BYTES or boot[510:512] != b'\x55\xaa':
        raise ValueError('FAT boot sector signature absent')
    bytes_per_sector = struct.unpack_from('<H', boot, 11)[0]
    sectors_per_cluster = boot[13]
    reserved_sectors = struct.unpack_from('<H', boot, 14)[0]
    fat_count = boot[16]
    root_entries = struct.unpack_from('<H', boot, 17)[0]
    total_sectors_16 = struct.unpack_from('<H', boot, 19)[0]
    fat_size_16 = struct.unpack_from('<H', boot, 22)[0]
    total_sectors_32 = struct.unpack_from('<I', boot, 32)[0]
    # Bytes 36..39 are FATSz32 only when FATSz16 is zero. In a FAT12/16
    # extended BPB they hold drive/signature/serial fields instead.
    fat_size_32 = (struct.unpack_from('<I', boot, 36)[0]
                   if fat_size_16 == 0 else 0)
    total_sectors = total_sectors_16 or total_sectors_32
    fat_size = fat_size_16 or fat_size_32
    if (bytes_per_sector != SECTOR_BYTES or not sectors_per_cluster or
            sectors_per_cluster & (sectors_per_cluster - 1) or
            not reserved_sectors or not fat_count or not fat_size or
            total_sectors != size // SECTOR_BYTES):
        raise ValueError('FAT BPB geometry does not match image size')
    if total_sectors_16 and total_sectors_32:
        raise ValueError('FAT BPB has both 16-bit and 32-bit sector counts')
    if fat_size_16 and root_entries == 0:
        raise ValueError('FAT16 BPB lacks a fixed-root directory')
    if fat_size_32 and root_entries != 0:
        raise ValueError('FAT32 BPB has a fixed-root directory')
    root_directory_sectors = (root_entries * 32 + SECTOR_BYTES - 1) // SECTOR_BYTES
    data_sectors = (total_sectors - reserved_sectors -
                    fat_count * fat_size - root_directory_sectors)
    if data_sectors <= 0:
        raise ValueError('FAT BPB leaves no data clusters')
    cluster_count = data_sectors // sectors_per_cluster
    if fat_size_32:
        if cluster_count < 65525:
            raise ValueError('FAT32 cluster count is below the FAT32 range')
        fat_capacity = fat_size * SECTOR_BYTES // 4
        fat_variant = 'FAT32'
    else:
        if cluster_count >= 65525:
            raise ValueError('FAT12/16 cluster count exceeds the FAT16 range')
        fat_capacity = (fat_size * SECTOR_BYTES * 2 // 3
                        if cluster_count < 4085 else
                        fat_size * SECTOR_BYTES // 2)
        fat_variant = 'FAT16' if cluster_count >= 4085 else 'FAT12'
    if fat_capacity < cluster_count + 2:
        raise ValueError('FAT BPB allocation table is too small for its clusters')
    if fat_size_32:
        root_cluster = struct.unpack_from('<I', boot, 44)[0]
        fsinfo_sector = struct.unpack_from('<H', boot, 48)[0]
        backup_sector = struct.unpack_from('<H', boot, 50)[0]
        if not 2 <= root_cluster < cluster_count + 2:
            raise ValueError('FAT32 root cluster is outside the data region')
        if fsinfo_sector != 0xffff and fsinfo_sector >= reserved_sectors:
            raise ValueError('FAT32 FSInfo sector is outside the reserved region')
        if backup_sector != 0xffff and backup_sector >= reserved_sectors:
            raise ValueError('FAT32 backup boot sector is outside the reserved region')
    return {'bytes_per_sector': bytes_per_sector,
            'sectors_per_cluster': sectors_per_cluster,
            'reserved_sectors': reserved_sectors,
            'fat_count': fat_count, 'total_sectors': total_sectors,
            'fat_size_sectors': fat_size,
            'cluster_count': cluster_count, 'fat_variant': fat_variant}


def bootloader_header(handle, size, first_partition_byte):
    if size < 32:
        raise ValueError('bootloader image is shorter than the eGON header')
    handle.seek(0)
    header = handle.read(32)
    if header[4:12] != BOOTLOADER_MAGIC:
        raise ValueError('bootloader eGON.BT0 signature absent at offset 4')
    checksum, declared_length = struct.unpack_from('<II', header, 12)
    if (declared_length < 32 or declared_length % 4 or
            declared_length > size):
        raise ValueError('bootloader eGON length is invalid for input file')
    max_length = first_partition_byte - BOOTLOADER_OFFSET_BYTES
    if size > max_length:
        raise ValueError('bootloader image overlaps the first partition')
    handle.seek(0)
    remaining = declared_length
    digest_sum = 0
    while remaining:
        chunk = bytearray(handle.read(min(COPY_BYTES, remaining)))
        if not chunk:
            raise ValueError('bootloader shortened during checksum validation')
        chunk_start = declared_length - remaining
        if chunk_start < 16 and chunk_start + len(chunk) > 12:
            lo = max(12 - chunk_start, 0)
            hi = min(16 - chunk_start, len(chunk))
            chunk[lo:hi] = struct.pack('<I', BOOTLOADER_CHECKSUM_STAMP)[
                lo + chunk_start - 12:hi + chunk_start - 12]
        for offset in range(0, len(chunk), 4):
            digest_sum = (digest_sum + struct.unpack_from('<I', chunk,
                                                         offset)[0]) & 0xffffffff
        remaining -= len(chunk)
    if digest_sum != checksum:
        raise ValueError('bootloader eGON checksum mismatch')
    return {'signature': BOOTLOADER_MAGIC.decode('ascii'),
            'declared_checksum_length': declared_length,
            'checksum': f'{checksum:08x}',
            'offset_bytes': BOOTLOADER_OFFSET_BYTES,
            'maximum_file_bytes': max_length}


def make_gpt(card_bytes, volumes):
    if card_bytes < hfs.MIN_CARD_BYTES or card_bytes % SECTOR_BYTES:
        raise ValueError('card size must be at least 64 MiB and sector aligned')
    sectors = card_bytes // SECTOR_BYTES
    card_last_lba = sectors - 1
    backup_entries_lba = card_last_lba - GPT_ENTRY_SECTORS
    last_usable_lba = backup_entries_lba - 1

    entries = bytearray(GPT_ENTRY_COUNT * GPT_ENTRY_BYTES)
    cursor = FIRST_PARTITION_LBA
    placements = []
    identity_parts = []
    for index, volume in enumerate(volumes):
        size = volume['size_bytes']
        if size <= 0 or size % SECTOR_BYTES:
            raise ValueError(f'{volume["role"]} image must be positive and sector aligned')
        first_lba = volume.get('first_lba', align_up(cursor, PARTITION_ALIGNMENT_SECTORS))
        if first_lba < cursor or first_lba % PARTITION_ALIGNMENT_SECTORS:
            raise ValueError('overlapping or unaligned partition')
        last_lba = first_lba + size // SECTOR_BYTES - 1
        if last_lba > last_usable_lba:
            raise ValueError('requested card size is too small for all partitions and backup GPT')
        partition_guid = uuid.uuid5(
            hfs.GUID_NAMESPACE, f'{volume["role"]}:{volume["sha256"]}')
        entry_offset = index * GPT_ENTRY_BYTES
        entries[entry_offset:entry_offset + 16] = volume['type_guid'].bytes_le
        entries[entry_offset + 16:entry_offset + 32] = partition_guid.bytes_le
        struct.pack_into('<QQQ', entries, entry_offset + 32,
                         first_lba, last_lba, volume.get('attributes', 0))
        encoded_name = volume['gpt_name'].encode('utf-16le')
        entries[entry_offset + 56:entry_offset + 56 + len(encoded_name)] = encoded_name
        placements.append({'ordinal': index + 1, 'role': volume['role'],
                           'bsd_name': f'disk0s{index + 1}',
                           'gpt_name': volume['gpt_name'],
                           'partition_guid': str(partition_guid),
                           'first_lba': first_lba, 'last_lba': last_lba,
                           'size_bytes': size,
                           'byte_offset': first_lba * SECTOR_BYTES})
        identity_parts.append(f'{volume["role"]}:{volume["sha256"]}')
        cursor = last_lba + 1

    entries_crc = zlib.crc32(entries)
    disk_guid = uuid.uuid5(hfs.GUID_NAMESPACE,
                           'standalone:' + ':'.join(identity_parts) +
                           f':{card_bytes}')

    def header(my_lba, alternate_lba, entries_lba):
        block = bytearray(SECTOR_BYTES)
        struct.pack_into('<8sIIIIQQQQ16sQIII', block, 0,
                         b'EFI PART', 0x00010000, 92, 0, 0,
                         my_lba, alternate_lba, FIRST_PARTITION_LBA,
                         last_usable_lba, disk_guid.bytes_le,
                         entries_lba, GPT_ENTRY_COUNT, GPT_ENTRY_BYTES,
                         entries_crc)
        struct.pack_into('<I', block, 16, zlib.crc32(block[:92]))
        return bytes(block)

    mbr = bytearray(SECTOR_BYTES)
    struct.pack_into('<B3sB3sII', mbr, 446, 0, b'\x00\x02\x00', 0xee,
                     b'\xff\xff\xff', 1, card_last_lba)
    mbr[510:512] = b'\x55\xaa'
    return (bytes(mbr), header(1, card_last_lba, 2), bytes(entries),
            header(card_last_lba, 1, backup_entries_lba),
            {'disk_guid': str(disk_guid),
             'primary_entries_lba': 2,
             'backup_entries_lba': backup_entries_lba,
             'first_usable_lba': FIRST_PARTITION_LBA,
             'last_usable_lba': last_usable_lba,
             'card_last_lba': card_last_lba,
             'partition_entries_crc32': f'{entries_crc:08x}',
             'partitions': placements})


def copy_and_hash(source, destination, size):
    source.seek(0)
    digest = hashlib.sha256()
    remaining = size
    while remaining:
        chunk = source.read(min(COPY_BYTES, remaining))
        if not chunk:
            raise ValueError('input shortened during copy')
        destination.write(chunk)
        digest.update(chunk)
        remaining -= len(chunk)
    return digest.hexdigest()


def hash_region(card, offset, size):
    card.seek(offset)
    digest = hashlib.sha256()
    remaining = size
    while remaining:
        chunk = card.read(min(COPY_BYTES, remaining))
        if not chunk:
            raise ValueError('output image shortened during readback')
        digest.update(chunk)
        remaining -= len(chunk)
    return digest.hexdigest()


def build(root_hfs, data_hfs, boot_fat, out, bootloader=None,
          card_bytes=1024 * 1024 * 1024):
    out = hfs.output_path(out)
    out.mkdir(exist_ok=False)
    image_final = out / 'pinephone-standalone.img'
    image_temp = out / '.pinephone-standalone.img.tmp'
    manifest_path = out / 'manifest.json'
    report = {'schema_version': 1, 'passed': False,
              'image': str(image_final), 'physical_device_written': False,
              'apple_os_booted': False,
              'bootloader_present': bootloader is not None,
              'boot_artifacts_present': bootloader is not None,
              'standalone_boot_claim': False,
              'status': ('boot_artifacts_present' if bootloader else
                         'storage_layout_only')}
    inputs = []
    try:
        if Path(root_hfs).is_symlink() or Path(data_hfs).is_symlink():
            raise ValueError('symlinked HFS input is forbidden')
        root = hfs.inspect_volume(root_hfs)
        inputs.append(root)
        data = hfs.inspect_volume(data_hfs)
        inputs.append(data)
        boot = inspect_regular(boot_fat)
        inputs.append(boot)
        if root[3] % SECTOR_BYTES or data[3] % SECTOR_BYTES:
            raise ValueError('HFS volumes must be sector aligned')
        fat_geometry = fat_bpb(boot[1], boot[3])
        root_header = root[4]
        data_header = data[4]
        volumes = [
            {'role': 'root', 'path': str(root[0]), 'handle': root[1],
             'size_bytes': root[3], 'sha256': root[5],
             'volume_type': root_header[0], 'volume_version': root_header[1],
             'block_size': root_header[2], 'total_blocks': root_header[3],
             'type_guid': APPLE_HFS_GUID, 'gpt_name': 'AppleHV HFS root'},
            {'role': 'data', 'path': str(data[0]), 'handle': data[1],
             'size_bytes': data[3], 'sha256': data[5],
             'volume_type': data_header[0], 'volume_version': data_header[1],
             'block_size': data_header[2], 'total_blocks': data_header[3],
             'type_guid': APPLE_HFS_GUID, 'gpt_name': 'AppleHV HFS data'},
            {'role': 'boot', 'path': str(boot[0]), 'handle': boot[1],
             'size_bytes': boot[3], 'sha256': boot[4],
             'fat': fat_geometry, 'type_guid': MICROSOFT_BASIC_DATA_GUID,
             'attributes': 1 << 2,
             'gpt_name': 'AppleHV boot'},
        ]
        boot_info = None
        bootloader_input = None
        if bootloader is not None:
            bootloader_input = inspect_regular(bootloader)
            inputs.append(bootloader_input)
            boot_info = bootloader_header(
                bootloader_input[1], bootloader_input[3],
                FIRST_PARTITION_LBA * SECTOR_BYTES)
        mbr, primary, entries, backup, geometry = make_gpt(card_bytes, volumes)
        report.update({'card_bytes': card_bytes, 'card_sha256': None,
                       'bootloader': boot_info,
                       'bootloader_input_sha256': (bootloader_input[4]
                                                   if bootloader_input else None),
                       'gpt': geometry,
                       'inputs': []})
        flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW
        image_fd = os.open(image_temp, flags, 0o600)
        with os.fdopen(image_fd, 'w+b') as image:
            image.truncate(card_bytes)
            image.seek(0)
            image.write(mbr)
            image.write(primary)
            image.write(entries)
            image.seek(geometry['backup_entries_lba'] * SECTOR_BYTES)
            image.write(entries)
            image.write(backup)
            for volume, placement in zip(volumes, geometry['partitions']):
                image.seek(placement['byte_offset'])
                volume['copied_sha256'] = copy_and_hash(
                    volume['handle'], image, volume['size_bytes'])
            if bootloader_input:
                image.seek(BOOTLOADER_OFFSET_BYTES)
                bootloader_copied = copy_and_hash(
                    bootloader_input[1], image, bootloader_input[3])
                if bootloader_copied != bootloader_input[4]:
                    raise ValueError('bootloader input changed during copy')
            image.flush()
            os.fsync(image.fileno())

        with image_temp.open('rb') as image:
            readbacks = []
            for volume, placement in zip(volumes, geometry['partitions']):
                readback = hash_region(image, placement['byte_offset'],
                                       volume['size_bytes'])
                if readback != volume['sha256'] or readback != volume['copied_sha256']:
                    raise ValueError(f'{volume["role"]} partition readback hash mismatch')
                readbacks.append(readback)
            bootloader_readback = None
            if bootloader_input:
                bootloader_readback = hash_region(
                    image, BOOTLOADER_OFFSET_BYTES, bootloader_input[3])
                if bootloader_readback != bootloader_input[4]:
                    raise ValueError('bootloader image readback hash mismatch')
            card_hash = hfs.sha256_stream(image, card_bytes)

        for source in inputs:
            after = hfs.sha256_stream(source[1], source[3])
            now = os.fstat(source[1].fileno())
            if after != source[4] and source is not root and source is not data:
                raise ValueError('an input changed during image construction')
            if source in (root, data):
                if after != source[5]:
                    raise ValueError('HFS input changed during image construction')
            if now.st_size != source[3]:
                raise ValueError('input size changed during image construction')
        os.link(image_temp, image_final, follow_symlinks=False)
        image_temp.unlink()
        input_reports = []
        for volume, readback, source in zip(volumes, readbacks, inputs[:3]):
            input_reports.append({
                'role': volume['role'], 'source': volume['path'],
                'source_bytes': volume['size_bytes'],
                'source_sha256_before': volume['sha256'],
                'copied_sha256': volume['copied_sha256'],
                'image_readback_sha256': readback,
                'source_sha256_after': hfs.sha256_stream(source[1], source[3]),
                'gpt_ordinal': geometry['partitions'][len(input_reports)]['ordinal'],
                'first_lba': geometry['partitions'][len(input_reports)]['first_lba'],
                'last_lba': geometry['partitions'][len(input_reports)]['last_lba'],
                'filesystem': (volume['volume_type'] if volume['role'] != 'boot'
                               else volume['fat']['fat_variant']),
            })
        report.update({'passed': True, 'card_sha256': card_hash,
                       'inputs_preserved': True, 'inputs': input_reports,
                       'bootloader_image_readback_sha256': bootloader_readback,
                       'bootloader_input_sha256_after': (
                           hfs.sha256_stream(bootloader_input[1], bootloader_input[3])
                           if bootloader_input else None)})
    except (OSError, ValueError) as error:
        report['error'] = str(error)
        if image_temp.exists():
            image_temp.unlink()
    finally:
        for source in inputs:
            source[1].close()
        with manifest_path.open('x') as handle:
            json.dump(report, handle, indent=2, sort_keys=True)
            handle.write('\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root-hfs', required=True, type=Path)
    parser.add_argument('--data-hfs', required=True, type=Path)
    parser.add_argument('--boot-fat', required=True, type=Path)
    parser.add_argument('--bootloader', type=Path,
                        help='optional checksummed eGON.BT0 image placed at byte 131072')
    parser.add_argument('--card-bytes', type=int, default=1024 * 1024 * 1024,
                        help='supported image size; default 1 GiB')
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    result = build(args.root_hfs, args.data_hfs, args.boot_fat, args.out,
                   args.bootloader, args.card_bytes)
    print(json.dumps(result, indent=2, sort_keys=True))
    sys.exit(0 if result['passed'] else 1)
