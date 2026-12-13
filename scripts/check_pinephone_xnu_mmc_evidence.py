#!/usr/bin/env python3
"""Check bounded private MMC UART evidence against a read-only SD card.

This verifies reported sector transfers and IOKit registration markers. It
does not establish a mounted root filesystem or a userspace boot.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import stat
import struct
import sys
import uuid
import zlib


CARD_BYTES = 64 * 1024 * 1024
MAX_HFS_CARD_BYTES = 1024 * 1024 * 1024
UART_MAX_BYTES = 1024 * 1024
SECTOR_BYTES = 512
MEDIA_NAME = 'AppleHV A64 MMC0 fixture Media'
OBJECT_NAME = 'AppleHVA64MMCBlockDevice'
PARTITION_NAME = 'AppleHV synthetic@1'
HFS_PARTITION_NAME = 'AppleHV HFS root@1'
APPLE_HFS_GUID = uuid.UUID('48465300-0000-11aa-aa11-00306543ecac')
CAPACITY = re.compile(r'AppleHV MMC: capacity blocks=(\d+) expected=(\d+)')

REQUEST = re.compile(r'AppleHV MMC: request block=(\d+) count=(\d+) '
                     r'length=(\d+) direction=(\d+)')
SECTOR = re.compile(r'AppleHV MMC: sector=(\d+) status=([0-9a-fA-F]+) '
                    r'fnv=([0-9a-fA-F]+)')
COPIED = re.compile(r'AppleHV MMC: descriptor copied=(\d+) offset=(\d+)')
COMPLETION = re.compile(r'AppleHV MMC: completion=(\d+) status=([0-9a-fA-F]+) '
                        r'bytes=(\d+) high=(\d+)')
META = re.compile(r'AppleHV MMC: meta registration=0 lookup=(0x[0-9a-fA-F]+) '
                  r'expected=(0x[0-9a-fA-F]+)')
CONTROLLER = re.compile(r'AppleHV MMC: controller ready RCA=([0-9a-fA-F]+)')
PANIC = re.compile(r'(?i)(?:^|[^a-z])panic(?:\s|\(|:)')


def fnv1a32(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def inspect_hfs_card(card, card_size):
    """Read only bounded GPT sectors and the partition's HFS volume header."""
    last_disk_lba = card_size // SECTOR_BYTES - 1

    def read_at(offset, size):
        card.seek(offset)
        data = card.read(size)
        if len(data) != size:
            raise ValueError('card shortened during GPT/HFS inspection')
        return data

    def header(lba, alternate, entries_lba):
        data = read_at(lba * SECTOR_BYTES, SECTOR_BYTES)
        if data[:8] != b'EFI PART':
            raise ValueError('GPT header signature missing')
        size = struct.unpack_from('<I', data, 12)[0]
        if size != 92:
            raise ValueError('GPT header size is not 92')
        recorded = struct.unpack_from('<I', data, 16)[0]
        copy = bytearray(data[:size])
        copy[16:20] = bytes(4)
        if zlib.crc32(copy) != recorded:
            raise ValueError('GPT header CRC mismatch')
        my_lba, other_lba, first_usable, last_usable = struct.unpack_from(
            '<QQQQ', data, 24)
        entry_lba, entry_count, entry_size, entry_crc = struct.unpack_from(
            '<QIII', data, 72)
        if ((my_lba, other_lba, entry_lba) !=
                (lba, alternate, entries_lba) or
                (entry_count, entry_size) != (128, 128) or
                first_usable < 34 or last_usable >= last_disk_lba - 32 or
                first_usable > last_usable):
            raise ValueError('GPT header geometry mismatch')
        return first_usable, last_usable, entry_crc

    first, last, primary_crc = header(1, last_disk_lba, 2)
    backup_first, backup_last, backup_crc = header(
        last_disk_lba, 1, last_disk_lba - 32)
    if (first, last, primary_crc) != (backup_first, backup_last, backup_crc):
        raise ValueError('primary and backup GPT disagree')
    entries = read_at(2 * SECTOR_BYTES, 128 * 128)
    backup_entries = read_at((last_disk_lba - 32) * SECTOR_BYTES, 128 * 128)
    if (entries != backup_entries or zlib.crc32(entries) != primary_crc):
        raise ValueError('GPT entry array CRC or backup mismatch')
    if uuid.UUID(bytes_le=entries[:16]) != APPLE_HFS_GUID:
        raise ValueError('partition type is not Apple HFS')
    partition_first, partition_last = struct.unpack_from('<QQ', entries, 32)
    if (partition_first < first or partition_last > last or
            partition_first + 2 > partition_last):
        raise ValueError('HFS partition range is outside usable GPT area')
    name = entries[56:128].decode('utf-16le').split('\0', 1)[0]
    if name != 'AppleHV HFS root':
        raise ValueError('HFS partition name does not match expected fixture')
    volume = read_at((partition_first + 2) * SECTOR_BYTES, SECTOR_BYTES)
    signature = volume[:2]
    version = struct.unpack_from('>H', volume, 2)[0]
    if (signature, version) not in ((b'H+', 4), (b'HX', 5)):
        raise ValueError('HFS+/HFSX header absent at partition offset 1024')
    block_size, total_blocks = struct.unpack_from('>II', volume, 40)
    if (block_size < SECTOR_BYTES or block_size & (block_size - 1) or
            not total_blocks or
            block_size * total_blocks !=
            (partition_last - partition_first + 1) * SECTOR_BYTES):
        raise ValueError('HFS volume geometry does not match GPT partition')
    return {'partition_first_lba': partition_first,
            'partition_last_lba': partition_last,
            'hfs_header_lba': partition_first + 2,
            'hfs_volume_type': 'HFS+' if signature == b'H+' else 'HFSX',
            'hfs_block_size': block_size, 'hfs_total_blocks': total_blocks}


def check(uart_path, card_path, expected='positive'):
    if expected not in ('positive', 'invalid-gpt', 'hfs-probe'):
        raise ValueError('expected must be positive, invalid-gpt or hfs-probe')
    uart_path = Path(uart_path).resolve(strict=True)
    card_path = Path(card_path).resolve(strict=True)
    uart_size = uart_path.stat().st_size
    card_size = card_path.stat().st_size
    if uart_size > UART_MAX_BYTES:
        raise ValueError('UART exceeds 1 MiB evidence bound')
    if expected == 'hfs-probe':
        if (not stat.S_ISREG(card_path.stat().st_mode) or
                not CARD_BYTES <= card_size <= MAX_HFS_CARD_BYTES or
                card_size & (card_size - 1)):
            raise ValueError('HFS card must be a regular power-of-two '
                             '64 MiB..1 GiB SDSC image')
    elif card_size != CARD_BYTES:
        raise ValueError('card must be exactly 64 MiB')
    uart_bytes = uart_path.read_bytes()
    lines = uart_bytes.decode('utf-8', errors='replace').replace('\r', '\n').splitlines()
    marker = lambda value: any(value in line for line in lines)
    meta_ok = any((match := META.search(line)) and
                  int(match[1], 16) == int(match[2], 16) != 0
                  for line in lines)
    controller_ok = any((match := CONTROLLER.search(line)) and
                        int(match[1], 16) != 0 for line in lines)
    markers = {
        'module_loaded': marker('AppleHV MMC: storage loaded=1'),
        'class_registered': meta_ok and
            marker(f'Registering: IOService:/{OBJECT_NAME}'),
        'controller_ready': controller_ok,
        'service_registration_requested': marker(
            'AppleHV MMC: service registration requested'),
        'driver_started': marker(
            f'IOBlockStorageDriver::start({OBJECT_NAME}) <1>'),
        'gpt_probe_failed': marker('IOGUIDPartitionScheme::probe fails'),
        'gpt_started': marker(
            f'IOGUIDPartitionScheme::start({MEDIA_NAME}) <1>'),
        'synthetic_partition_registered': marker(
            f'Registering: ../IOGUIDPartitionScheme/{PARTITION_NAME}'),
        'boot_device_seen': marker('Got boot device = '),
        'gpt_boot_device_seen': marker(
            f'Got boot device = IOService:/{OBJECT_NAME}/'
            f'IOBlockStorageDriver/{MEDIA_NAME}/IOGUIDPartitionScheme/'
            f'{PARTITION_NAME}'),
        'hfs_partition_registered': marker(
            f'Registering: ../IOGUIDPartitionScheme/{HFS_PARTITION_NAME}'),
        'hfs_boot_device_seen': marker(
            f'Got boot device = IOService:/{OBJECT_NAME}/'
            f'IOBlockStorageDriver/{MEDIA_NAME}/IOGUIDPartitionScheme/'
            f'{HFS_PARTITION_NAME}'),
        'bsd_root_selected': marker('BSD root: disk0s1,'),
        'fdisk_fallback_boot_device_seen': marker(
            f'Got boot device = IOService:/{OBJECT_NAME}/'
            f'IOBlockStorageDriver/{MEDIA_NAME}/IOFDiskPartitionScheme/'),
    }
    errors = []
    if any(PANIC.search(line) for line in lines):
        errors.append('panic marker present')
    if marker('AppleHV MMC: request rejected') or marker(
            'AppleHV MMC: duplicate pending completion'):
        errors.append('rejected request or duplicate pending completion present')

    count = 0
    pending = None
    stage = 0
    completed_lbas = set()
    hfs_card = {}
    capacity_matched = False
    with card_path.open('rb') as card:
        if expected == 'hfs-probe':
            try:
                hfs_card = inspect_hfs_card(card, card_size)
            except (ValueError, UnicodeError) as error:
                errors.append(f'HFS card invalid: {error}')
            capacity = [CAPACITY.search(line) for line in lines]
            capacity = [match for match in capacity if match]
            capacity_matched = (len(capacity) == 1 and
                                int(capacity[0][1]) == card_size // SECTOR_BYTES and
                                int(capacity[0][2]) == card_size // SECTOR_BYTES)
            if not capacity_matched:
                errors.append('MMC capacity does not match card sector count')
        for number, line in enumerate(lines, 1):
            recognized = None
            for kind, pattern in (('request', REQUEST), ('sector', SECTOR),
                                  ('copied', COPIED), ('completion', COMPLETION)):
                match = pattern.search(line)
                if match:
                    recognized = kind
                    break
            if recognized is None:
                if 'AppleHV MMC: request block=' in line or 'AppleHV MMC: sector=' in line or 'AppleHV MMC: descriptor copied=' in line or 'AppleHV MMC: completion=' in line:
                    errors.append(f'line {number}: malformed transfer marker')
                continue
            values = [int(part, 16 if recognized in ('sector', 'completion') and
                          index == 1 else 16 if recognized == 'sector' and
                          index == 2 else 10)
                      for index, part in enumerate(match.groups())]
            if recognized == 'request':
                if pending is not None:
                    errors.append(f'line {number}: new request before completion')
                block, request_count, length, direction = values
                if (request_count, length, direction) != (1, 512, 1):
                    errors.append(f'line {number}: invalid request shape')
                if block >= card_size // SECTOR_BYTES:
                    errors.append(f'line {number}: block outside card')
                pending = block
                stage = 1
            elif recognized == 'sector':
                block, status, logged_fnv = values
                if stage != 1 or block != pending:
                    errors.append(f'line {number}: sector LBA or order mismatch')
                if status != 0xc:
                    errors.append(f'line {number}: sector status is not 0xc')
                if block < card_size // SECTOR_BYTES:
                    card.seek(block * SECTOR_BYTES)
                    sector = card.read(SECTOR_BYTES)
                    if len(sector) != SECTOR_BYTES or fnv1a32(sector) != logged_fnv:
                        errors.append(f'line {number}: sector FNV mismatch')
                stage = 2
            elif recognized == 'copied':
                if stage != 2 or values != [512, 0]:
                    errors.append(f'line {number}: descriptor copy mismatch')
                stage = 3
            else:
                identifier, status, byte_count, high = values
                if stage != 3:
                    errors.append(f'line {number}: completion out of order')
                if identifier != count + 1:
                    errors.append(f'line {number}: completion ID is not next monotonic ID')
                if (status, byte_count, high) != (0, 512, 0):
                    errors.append(f'line {number}: completion result mismatch')
                count += 1
                if pending is not None and stage == 3:
                    completed_lbas.add(pending)
                pending = None
                stage = 0
    if pending is not None:
        errors.append('last request has no complete transfer sequence')
    if count == 0:
        errors.append('no completed reads')
    for key in ('module_loaded', 'class_registered', 'controller_ready',
                'service_registration_requested', 'driver_started'):
        if not markers[key]:
            errors.append(f'missing {key} marker')
    if expected == 'invalid-gpt' and not markers['gpt_probe_failed']:
        errors.append('missing explicit GPT rejection; absence alone is insufficient')
    if expected == 'hfs-probe':
        for key in ('gpt_started', 'hfs_partition_registered',
                    'hfs_boot_device_seen', 'bsd_root_selected'):
            if not markers[key]:
                errors.append(f'missing {key} marker')
        if markers['synthetic_partition_registered'] or markers['gpt_boot_device_seen']:
            errors.append('synthetic partition markers in HFS probe')
        hfs_read_observed = (bool(hfs_card) and
                             hfs_card['hfs_header_lba'] in completed_lbas)
        if not hfs_read_observed:
            errors.append('no completed read of partition-relative HFS header')
    else:
        partition_keys = ('gpt_started', 'synthetic_partition_registered',
                          'gpt_boot_device_seen')
        for key in partition_keys:
            if markers[key] != (expected == 'positive'):
                errors.append(f'{key} disagrees with expected {expected} outcome')
        hfs_read_observed = False
    return {
        'schema_version': 1, 'passed': not errors, 'expected': expected,
        'uart_sha256': hashlib.sha256(uart_bytes).hexdigest(),
        'uart_bytes': uart_size, 'card_bytes': card_size,
        'completed_reads': count, 'transfer_sequences_valid': not any(
            'line ' in error or 'last request' in error or
            'no completed reads' in error for error in errors),
        **markers, **hfs_card,
        'hfs_card_valid': bool(hfs_card),
        'capacity_matched': capacity_matched,
        'hfs_metadata_read_observed': hfs_read_observed,
        'rejected_requests_absent': not any(
            'rejected request' in error for error in errors),
        'panic_absent': not any('panic marker' in error for error in errors),
        'root_mount_verified': False, 'userspace_boot_verified': False,
        'errors': errors,
    }


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--uart', required=True, type=Path)
    parser.add_argument('--card', required=True, type=Path)
    parser.add_argument('--expected', choices=('positive', 'invalid-gpt',
                                               'hfs-probe'),
                        default='positive')
    options = parser.parse_args()
    try:
        result = check(options.uart, options.card, options.expected)
    except (OSError, ValueError) as error:
        result = {'schema_version': 1, 'passed': False, 'error': str(error)}
    print(json.dumps(result, indent=2))
    sys.exit(0 if result['passed'] else 1)
