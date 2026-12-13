#!/usr/bin/env python3
"""Wrap a raw HFS+/HFSX volume in a disposable GPT SD card image.

The input is opened read-only. The card is a new regular file under work/;
this script never writes a device or replaces an existing output.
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
WORK = ROOT / 'work'
SECTOR_BYTES = 512
FIRST_LBA = 2048
ENTRY_COUNT = 128
ENTRY_BYTES = 128
ENTRY_SECTORS = ENTRY_COUNT * ENTRY_BYTES // SECTOR_BYTES
MIN_CARD_BYTES = 64 * 1024 * 1024
MAX_CARD_BYTES = 1024 * 1024 * 1024
SUPPORTED_CARD_BYTES = tuple(MIN_CARD_BYTES * (2 ** exponent)
                             for exponent in range(5))
PARTITION_ALIGNMENT_SECTORS = 2048
COPY_BYTES = 1024 * 1024
APPLE_HFS_GUID = uuid.UUID('48465300-0000-11aa-aa11-00306543ecac')
GUID_NAMESPACE = uuid.UUID('e1d0604e-744f-4d1b-9cb4-784813a9c3cb')


def sha256_stream(handle, limit=None):
    handle.seek(0)
    digest = hashlib.sha256()
    remaining = limit
    while remaining is None or remaining:
        chunk = handle.read(COPY_BYTES if remaining is None else
                            min(COPY_BYTES, remaining))
        if not chunk:
            if remaining is not None:
                raise ValueError('input shortened during hashing')
            break
        digest.update(chunk)
        if remaining is not None:
            remaining -= len(chunk)
    return digest.hexdigest()


def volume_header(handle, size):
    if size < 1536 or size % SECTOR_BYTES:
        raise ValueError('raw HFS volume must contain aligned header and sectors')
    handle.seek(1024)
    header = handle.read(SECTOR_BYTES)
    signature = header[:2]
    version = struct.unpack_from('>H', header, 2)[0]
    if (signature, version) not in ((b'H+', 4), (b'HX', 5)):
        raise ValueError('raw HFS+/HFSX volume header absent at offset 1024')
    block_size, total_blocks = struct.unpack_from('>II', header, 40)
    if (block_size < SECTOR_BYTES or block_size & (block_size - 1) or
            not total_blocks or block_size * total_blocks != size):
        raise ValueError('HFS blockSize*totalBlocks does not equal file size')
    return ('HFS+' if signature == b'H+' else 'HFSX', version,
            block_size, total_blocks)


def gpt(card_bytes, volume_bytes, source_sha256, data_volume_bytes=None,
        data_sha256=None):
    if card_bytes % SECTOR_BYTES or card_bytes not in SUPPORTED_CARD_BYTES:
        raise ValueError('card size must be a supported power of two from 64 MiB to 1 GiB')
    if volume_bytes <= 0 or volume_bytes % SECTOR_BYTES:
        raise ValueError('HFS volume size must be positive and sector aligned')
    if (data_volume_bytes is None) != (data_sha256 is None):
        raise ValueError('data volume size and hash must be supplied together')
    sectors = card_bytes // SECTOR_BYTES
    last_lba = sectors - 1
    root_last = FIRST_LBA + volume_bytes // SECTOR_BYTES - 1
    last_usable = last_lba - ENTRY_SECTORS - 1
    data_first = None
    data_last = None
    if data_volume_bytes is not None:
        if data_volume_bytes <= 0 or data_volume_bytes % SECTOR_BYTES:
            raise ValueError('data HFS volume size must be positive and sector aligned')
        data_first = ((root_last + 1 + PARTITION_ALIGNMENT_SECTORS - 1) //
                      PARTITION_ALIGNMENT_SECTORS * PARTITION_ALIGNMENT_SECTORS)
        data_last = data_first + data_volume_bytes // SECTOR_BYTES - 1
    final_partition_last = data_last if data_last is not None else root_last
    if final_partition_last > last_usable:
        raise ValueError('HFS volume(s) overlap backup GPT')
    identity = source_sha256 if data_sha256 is None else (
        source_sha256 + ':' + data_sha256)
    disk_guid = uuid.uuid5(GUID_NAMESPACE, 'disk:' + identity)
    partition_guid = uuid.uuid5(GUID_NAMESPACE, 'hfs:' + source_sha256)
    entries = bytearray(ENTRY_COUNT * ENTRY_BYTES)
    entries[:16] = APPLE_HFS_GUID.bytes_le
    entries[16:32] = partition_guid.bytes_le
    struct.pack_into('<QQQ', entries, 32, FIRST_LBA, root_last, 0)
    name = 'AppleHV HFS root'.encode('utf-16le')
    entries[56:56 + len(name)] = name
    data_partition_guid = None
    if data_first is not None:
        data_partition_guid = uuid.uuid5(GUID_NAMESPACE,
                                         'hfs-data:' + data_sha256)
        second = ENTRY_BYTES
        entries[second:second + 16] = APPLE_HFS_GUID.bytes_le
        entries[second + 16:second + 32] = data_partition_guid.bytes_le
        struct.pack_into('<QQQ', entries, second + 32, data_first,
                         data_last, 0)
        data_name = 'AppleHV HFS data'.encode('utf-16le')
        entries[second + 56:second + 56 + len(data_name)] = data_name
    entry_crc = zlib.crc32(entries)

    def header(my_lba, alternate_lba, entries_lba):
        block = bytearray(SECTOR_BYTES)
        struct.pack_into('<8sIIIIQQQQ16sQIII', block, 0, b'EFI PART',
                         0x00010000, 92, 0, 0, my_lba, alternate_lba,
                         34, last_usable, disk_guid.bytes_le, entries_lba,
                         ENTRY_COUNT, ENTRY_BYTES, entry_crc)
        struct.pack_into('<I', block, 16, zlib.crc32(block[:92]))
        return bytes(block)

    mbr = bytearray(SECTOR_BYTES)
    struct.pack_into('<B3sB3sII', mbr, 446, 0, b'\x00\x02\x00', 0xee,
                     b'\xff\xff\xff', 1, last_lba)
    mbr[510:512] = b'\x55\xaa'
    return (bytes(mbr), header(1, last_lba, 2), bytes(entries),
            header(last_lba, 1, last_lba - ENTRY_SECTORS),
            {'disk_guid': str(disk_guid), 'partition_guid': str(partition_guid),
             'first_lba': FIRST_LBA, 'last_lba': root_last,
             'data_first_lba': data_first, 'data_last_lba': data_last,
             'data_partition_guid': (str(data_partition_guid)
                                     if data_partition_guid else None),
             'data_volume_bytes': data_volume_bytes,
             'last_usable_lba': last_usable, 'card_last_lba': last_lba,
             'partition_entries_crc32': f'{entry_crc:08x}'})


def output_path(out):
    out = Path(out).absolute()
    work = WORK.absolute()
    if '..' in out.parts:
        raise ValueError('output path may not contain ..')
    try:
        relative = out.relative_to(work)
    except ValueError as error:
        raise ValueError('output must be a new directory under work/') from error
    if not relative.parts:
        raise ValueError('output must be a new directory under work/')
    out.parent.resolve(strict=True)
    current = out.parent
    while current != work:
        if current.is_symlink():
            raise ValueError('symlinked output parent is forbidden')
        current = current.parent
    if out.is_symlink():
        raise ValueError('symlinked output destination is forbidden')
    return out


def choose_card_bytes(required_last_lba, requested=None):
    if requested is not None:
        try:
            requested = int(requested)
        except (TypeError, ValueError) as error:
            raise ValueError('card size must be an integer number of bytes') from error
        if requested not in SUPPORTED_CARD_BYTES:
            raise ValueError('card size must be a supported power of two from 64 MiB to 1 GiB')
        if required_last_lba > requested // SECTOR_BYTES - ENTRY_SECTORS - 2:
            raise ValueError('requested card size is too small for HFS volume(s)')
        return requested
    for candidate in SUPPORTED_CARD_BYTES:
        if required_last_lba <= candidate // SECTOR_BYTES - ENTRY_SECTORS - 2:
            return candidate
    raise ValueError('HFS volume(s) exceed 1 GiB SDSC card bound')


def inspect_volume(path):
    resolved = Path(path).resolve(strict=True)
    fd = os.open(resolved, os.O_RDONLY | os.O_NOFOLLOW)
    handle = os.fdopen(fd, 'rb')
    try:
        source_stat = os.fstat(handle.fileno())
        if not stat.S_ISREG(source_stat.st_mode):
            raise ValueError('input must be a regular raw HFS file')
        size = source_stat.st_size
        header = volume_header(handle, size)
        digest = sha256_stream(handle, size)
        return resolved, handle, source_stat, size, header, digest
    except Exception:
        handle.close()
        raise


def build(volume, out, data_volume=None, card_bytes=None):
    out = output_path(out)
    out.mkdir(exist_ok=False)
    report = {'schema_version': 1, 'passed': False,
              'synthetic_gpt_card': True, 'physical_device_written': False,
              'input_preserved': False, 'firmware_tested': False,
              'card': str(out / 'synthetic-hfs-sd.img')}
    temp = out / '.synthetic-hfs-sd.img.tmp'
    try:
        volumes = [inspect_volume(volume)]
        try:
            if data_volume is not None:
                volumes.append(inspect_volume(data_volume))
            root = volumes[0]
            data = volumes[1] if len(volumes) == 2 else None
            volume_path, source, source_stat, volume_bytes, root_header, before = root
            kind, version, block_size, total_blocks = root_header
            data_bytes = data[3] if data else None
            data_before = data[5] if data else None
            root_last = FIRST_LBA + volume_bytes // SECTOR_BYTES - 1
            data_first = (None if data is None else
                          ((root_last + 1 + PARTITION_ALIGNMENT_SECTORS - 1) //
                           PARTITION_ALIGNMENT_SECTORS *
                           PARTITION_ALIGNMENT_SECTORS))
            required_last = (data_first + data_bytes // SECTOR_BYTES - 1
                             if data else root_last)
            selected_card_bytes = choose_card_bytes(required_last, card_bytes)
            mbr, primary, entries, backup, geometry = gpt(
                selected_card_bytes, volume_bytes, before, data_bytes,
                data_before)
            flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW
            card_fd = os.open(temp, flags, 0o600)
            with os.fdopen(card_fd, 'wb') as card:
                card.truncate(selected_card_bytes)
                card.seek(0)
                card.write(mbr)
                card.write(primary)
                card.write(entries)
                card.seek((geometry['card_last_lba'] - ENTRY_SECTORS) *
                          SECTOR_BYTES)
                card.write(entries)
                card.write(backup)
                card.seek(FIRST_LBA * SECTOR_BYTES)
                source.seek(0)
                copied = hashlib.sha256()
                remaining = volume_bytes
                while remaining:
                    chunk = source.read(min(COPY_BYTES, remaining))
                    if not chunk:
                        raise ValueError('input shortened during copy')
                    card.write(chunk)
                    copied.update(chunk)
                    remaining -= len(chunk)
                data_copied = None
                if data:
                    data_source = data[1]
                    data_source.seek(0)
                    card.seek(geometry['data_first_lba'] * SECTOR_BYTES)
                    data_copied_hash = hashlib.sha256()
                    remaining = data_bytes
                    while remaining:
                        chunk = data_source.read(min(COPY_BYTES, remaining))
                        if not chunk:
                            raise ValueError('data input shortened during copy')
                        card.write(chunk)
                        data_copied_hash.update(chunk)
                        remaining -= len(chunk)
                    data_copied = data_copied_hash.hexdigest()
                card.flush()
                os.fsync(card.fileno())
            after = sha256_stream(source, volume_bytes)
            final_stat = os.fstat(source.fileno())
            if (before != copied.hexdigest() or before != after or
                    final_stat.st_size != volume_bytes):
                raise ValueError('input changed during card construction')
            if data:
                data_after = sha256_stream(data[1], data_bytes)
                data_stat = os.fstat(data[1].fileno())
                if (data_before != data_copied or data_before != data_after or
                        data_stat.st_size != data_bytes):
                    raise ValueError('data input changed during card construction')
        finally:
            for item in volumes:
                item[1].close()
        with temp.open('rb') as card:
            card_sha256 = sha256_stream(card, selected_card_bytes)
        final = out / 'synthetic-hfs-sd.img'
        os.link(temp, final, follow_symlinks=False)
        temp.unlink()
        report.update({'passed': True, 'input_preserved': True,
                       'input': str(volume), 'volume_type': kind,
                       'volume_version': version,
                       'volume_block_size': block_size,
                       'volume_total_blocks': total_blocks,
                       'volume_bytes': volume_bytes,
                       'data_input': str(data[0]) if data else None,
                       'data_volume_type': data[4][0] if data else None,
                       'data_volume_version': data[4][1] if data else None,
                       'data_volume_bytes': data_bytes,
                       'data_input_sha256_before': data_before,
                       'data_input_sha256_after': data_after if data else None,
                       'copied_data_volume_sha256': data_copied,
                       'input_sha256_before': before,
                       'input_sha256_after': after,
                       'copied_volume_sha256': copied.hexdigest(),
                       'card_bytes': selected_card_bytes, 'card_sha256': card_sha256,
                       'apple_hfs_type_guid': str(APPLE_HFS_GUID),
                       **geometry})
    except (OSError, ValueError) as error:
        report['error'] = str(error)
        if temp.exists():
            temp.unlink()
    finally:
        with (out / 'report.json').open('x') as handle:
            json.dump(report, handle, indent=2)
            handle.write('\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--volume', required=True, type=Path)
    parser.add_argument('--data-volume', type=Path)
    parser.add_argument('--card-bytes', type=int,
                        help='explicit supported power-of-two capacity from 64 MiB to 1 GiB')
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    result = build(args.volume, args.out, args.data_volume, args.card_bytes)
    print(json.dumps(result, indent=2))
    sys.exit(0 if result['passed'] else 1)
