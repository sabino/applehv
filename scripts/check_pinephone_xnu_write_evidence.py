#!/usr/bin/env python3
"""Correlate native MMC write UART events with two disposable raw card files.

This checks a host card delta and logged completions. It cannot establish a
filesystem mount, fresh-process readback, or power-loss durability.
"""
import argparse
from contextlib import ExitStack
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import sys


SECTOR_BYTES = 512
MAX_CARD_BYTES = 1024 * 1024 * 1024
MAX_UART_BYTES = 32 * 1024 * 1024
COPY_BYTES = 1024 * 1024
MAX_ERRORS = 64

REQUEST = re.compile(r'AppleHV MMC: request block=(\d+) count=(\d+) '
                     r'length=(\d+) direction=(\d+)')
READ_SECTOR = re.compile(r'AppleHV MMC: sector=(\d+) status=([0-9a-fA-F]+) '
                         r'fnv=([0-9a-fA-F]+)')
WRITE_SECTOR = re.compile(r'AppleHV MMC: write sector=(\d+) '
                          r'status=([0-9a-fA-F]+) fnv=([0-9a-fA-F]+)')
DESCRIPTOR_READ = re.compile(r'AppleHV MMC: descriptor read=(\d+) offset=(\d+)')
DESCRIPTOR_COPIED = re.compile(r'AppleHV MMC: descriptor copied=(\d+) offset=(\d+)')
COMPLETION = re.compile(r'AppleHV MMC: completion=(\d+) '
                        r'status=([0-9a-fA-F]+) bytes=(\d+) high=(\d+)')
PANIC = re.compile(r'(?i)(?:^|[^a-z])panic(?:\s|\(|:)')
TRANSFER_MARKERS = (
    'AppleHV MMC: request block=', 'AppleHV MMC: sector=',
    'AppleHV MMC: write sector=', 'AppleHV MMC: descriptor read=',
    'AppleHV MMC: descriptor copied=', 'AppleHV MMC: completion=',
)
FAILURE_MARKERS = (
    'AppleHV MMC: request rejected',
    'AppleHV MMC: duplicate pending completion',
    'AppleHV MMC: queue full',
    'AppleHV MMC: request failed transfer-result=',
    'AppleHV MMC: invalid transfer completion count=',
)


def fnv1a32(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def _open_regular(stack, path, maximum, label):
    path = Path(path).absolute()
    descriptor = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
    handle = stack.enter_context(os.fdopen(descriptor, 'rb'))
    info = os.fstat(handle.fileno())
    if not stat.S_ISREG(info.st_mode):
        raise ValueError(f'{label} must be a regular file')
    if info.st_size > maximum:
        raise ValueError(f'{label} exceeds size bound')
    return path, handle, info


def _sha256_stream(handle, size):
    handle.seek(0)
    digest = hashlib.sha256()
    remaining = size
    while remaining:
        chunk = handle.read(min(COPY_BYTES, remaining))
        if not chunk:
            raise ValueError('card shortened during hashing')
        digest.update(chunk)
        remaining -= len(chunk)
    if handle.read(1):
        raise ValueError('card grew during hashing')
    return digest.hexdigest()


def _parse_uart(lines, card_blocks, writable_first_lba,
                writable_block_count, add_error):
    pending = None
    next_completion = 1
    completed_writes = 0
    completed_write_sectors = 0
    completed_reads = 0
    final_writes = {}
    last_completed_write_lba = None
    trailing_incomplete_read = False
    patterns = (
        ('request', REQUEST), ('write_sector', WRITE_SECTOR),
        ('read_sector', READ_SECTOR), ('descriptor_read', DESCRIPTOR_READ),
        ('descriptor_copied', DESCRIPTOR_COPIED), ('completion', COMPLETION),
    )
    for number, line in enumerate(lines, 1):
        if PANIC.search(line):
            add_error(f'line {number}: panic marker present')
        for marker in FAILURE_MARKERS:
            if marker in line:
                add_error(f'line {number}: MMC failure marker: {marker}')
        event = None
        for kind, pattern in patterns:
            match = pattern.search(line)
            if match:
                event = kind, match
                break
        if event is None:
            if any(marker in line for marker in TRANSFER_MARKERS):
                add_error(f'line {number}: malformed transfer marker')
            continue
        kind, match = event
        if kind == 'request':
            block, count, length, direction = map(int, match.groups())
            if pending is not None:
                add_error(f'line {number}: new request before prior completion')
            if (direction not in (1, 2) or count < 1 or count > 128 or
                    length != count * SECTOR_BYTES or
                    block >= card_blocks or count > card_blocks - block):
                add_error(f'line {number}: invalid request shape, range or direction')
            if (direction == 2 and
                    (block < writable_first_lba or
                     block + count > writable_first_lba + writable_block_count)):
                add_error(f'line {number}: write request outside writable range')
            pending = {'block': block, 'count': count, 'direction': direction,
                       'index': 0, 'stage': 'descriptor' if direction == 2
                       else 'sector', 'writes': []}
            continue
        if pending is None:
            add_error(f'line {number}: {kind} without pending request')
            continue
        index = pending['index']
        expected_lba = pending['block'] + index
        if kind in ('descriptor_read', 'descriptor_copied'):
            copied, offset = map(int, match.groups())
            expected_kind = ('descriptor_read' if pending['direction'] == 2
                             else 'descriptor_copied')
            if (kind != expected_kind or pending['stage'] != 'descriptor' or
                    copied != SECTOR_BYTES or offset != index * SECTOR_BYTES):
                add_error(f'line {number}: descriptor transfer mismatch')
            pending['stage'] = 'sector' if pending['direction'] == 2 else 'next'
        elif kind in ('write_sector', 'read_sector'):
            lba = int(match[1])
            status = int(match[2], 16)
            checksum = int(match[3], 16)
            expected_kind = ('write_sector' if pending['direction'] == 2
                             else 'read_sector')
            if (kind != expected_kind or pending['stage'] != 'sector' or
                    lba != expected_lba or status != 0xc or
                    checksum > 0xffffffff):
                add_error(f'line {number}: sector LBA, status or order mismatch')
            if pending['direction'] == 2:
                pending['writes'].append((lba, checksum))
                pending['stage'] = 'next'
            else:
                pending['stage'] = 'descriptor'
        else:
            identifier = int(match[1])
            status = int(match[2], 16)
            byte_count = int(match[3])
            high = int(match[4])
            if pending['stage'] != 'complete':
                add_error(f'line {number}: completion before full transfer')
            if identifier != next_completion:
                add_error(f'line {number}: completion ID is not monotonic')
            if (status, byte_count, high) != (
                    0, pending['count'] * SECTOR_BYTES, 0):
                add_error(f'line {number}: completion result mismatch')
            if pending['direction'] == 2:
                if len(pending['writes']) != pending['count']:
                    add_error(f'line {number}: incomplete write-sector sequence')
                else:
                    for lba, checksum in pending['writes']:
                        final_writes[lba] = checksum
                        last_completed_write_lba = lba
                    completed_writes += 1
                    completed_write_sectors += pending['count']
            else:
                completed_reads += 1
            next_completion += 1
            pending = None
            continue
        if pending['stage'] == 'next':
            pending['index'] += 1
            pending['stage'] = ('complete' if pending['index'] == pending['count']
                                else 'descriptor' if pending['direction'] == 2
                                else 'sector')
    if pending is not None:
        if pending['direction'] == 2:
            add_error('trailing incomplete write request')
        else:
            trailing_incomplete_read = True
    return (final_writes, last_completed_write_lba, completed_writes,
            completed_write_sectors, completed_reads,
            trailing_incomplete_read)


def check(uart_path, before_path, after_path, writable_first_lba,
          writable_block_count):
    if (not isinstance(writable_first_lba, int) or
            not isinstance(writable_block_count, int) or
            writable_first_lba < 0 or writable_block_count <= 0):
        raise ValueError('writable range must be positive integer LBAs')
    errors = []
    suppressed_errors = 0

    def add_error(message):
        nonlocal suppressed_errors
        if len(errors) < MAX_ERRORS:
            errors.append(message)
        else:
            suppressed_errors += 1

    with ExitStack() as stack:
        before_path, before, before_info = _open_regular(
            stack, before_path, MAX_CARD_BYTES, 'before card')
        after_path, after, after_info = _open_regular(
            stack, after_path, MAX_CARD_BYTES, 'after card')
        uart_path, uart, uart_info = _open_regular(
            stack, uart_path, MAX_UART_BYTES, 'UART')
        card_bytes = before_info.st_size
        if (card_bytes == 0 or card_bytes % SECTOR_BYTES or
                after_info.st_size != card_bytes):
            raise ValueError('cards must have equal nonzero sector-aligned size')
        if (before_info.st_dev, before_info.st_ino) == (
                after_info.st_dev, after_info.st_ino):
            raise ValueError('before and after must be different regular files')
        card_blocks = card_bytes // SECTOR_BYTES
        if (writable_first_lba >= card_blocks or
                writable_block_count > card_blocks - writable_first_lba):
            raise ValueError('writable range exceeds card')
        before_sha256 = _sha256_stream(before, card_bytes)
        uart_bytes = uart.read(MAX_UART_BYTES + 1)
        if len(uart_bytes) != uart_info.st_size:
            raise ValueError('UART changed during read')
        lines = uart_bytes.decode('utf-8', errors='replace').replace(
            '\r', '\n').splitlines()
        (final_writes, last_completed_write_lba, completed_writes,
         completed_write_sectors, completed_reads,
         trailing_incomplete_read) = _parse_uart(
             lines, card_blocks, writable_first_lba, writable_block_count,
             add_error)
        before.seek(0)
        after.seek(0)
        before_during = hashlib.sha256()
        after_digest = hashlib.sha256()
        changed_sectors = 0
        changed_outside_range = 0
        changed_without_write = 0
        for start in range(0, card_bytes, COPY_BYTES):
            size = min(COPY_BYTES, card_bytes - start)
            old = before.read(size)
            new = after.read(size)
            if len(old) != size or len(new) != size:
                raise ValueError('card shortened during comparison')
            before_during.update(old)
            after_digest.update(new)
            if old == new:
                continue
            for offset in range(0, size, SECTOR_BYTES):
                if old[offset:offset + SECTOR_BYTES] == new[
                        offset:offset + SECTOR_BYTES]:
                    continue
                lba = (start + offset) // SECTOR_BYTES
                changed_sectors += 1
                if not (writable_first_lba <= lba <
                        writable_first_lba + writable_block_count):
                    changed_outside_range += 1
                    add_error(f'changed sector {lba} outside writable range')
                if lba not in final_writes:
                    changed_without_write += 1
                    add_error(f'changed sector {lba} lacks completed write')
        after_sha256 = after_digest.hexdigest()
        before_sha256_after = _sha256_stream(before, card_bytes)
        before_preserved = (before_sha256 == before_during.hexdigest() ==
                            before_sha256_after and
                            os.fstat(before.fileno()).st_size == card_bytes)
        if not before_preserved:
            add_error('before card changed during verification')
        after_matches_last_write = True
        for lba, logged_fnv in final_writes.items():
            after.seek(lba * SECTOR_BYTES)
            sector = after.read(SECTOR_BYTES)
            if len(sector) != SECTOR_BYTES or fnv1a32(sector) != logged_fnv:
                after_matches_last_write = False
                add_error(f'after-card FNV mismatch at written sector {lba}')
        after_sha256_after = _sha256_stream(after, card_bytes)
        after_stable = after_sha256 == after_sha256_after
        if not after_stable:
            add_error('after card changed during verification')
        if os.fstat(after.fileno()).st_size != card_bytes:
            add_error('after card size changed during verification')
        if completed_writes == 0:
            add_error('no completed writes')
        if changed_sectors == 0:
            add_error('no changed sectors')
        return {
            'schema_version': 1,
            'passed': not errors and suppressed_errors == 0,
            'uart_sha256': hashlib.sha256(uart_bytes).hexdigest(),
            'uart_bytes': len(uart_bytes),
            'before_card': str(before_path),
            'after_card': str(after_path),
            'card_bytes': card_bytes,
            'before_sha256': before_sha256,
            'before_sha256_after': before_sha256_after,
            'before_preserved': before_preserved,
            'after_sha256': after_sha256,
            'after_sha256_after': after_sha256_after,
            'after_stable': after_stable,
            'writable_first_lba': writable_first_lba,
            'writable_block_count': writable_block_count,
            'completed_writes': completed_writes,
            'completed_write_sectors': completed_write_sectors,
            'completed_reads': completed_reads,
            'last_written_lbas': len(final_writes),
            'last_completed_write_lba': last_completed_write_lba,
            'changed_sectors': changed_sectors,
            'changes_within_writable_range': changed_outside_range == 0,
            'changed_sectors_have_completed_writes': changed_without_write == 0,
            'after_matches_last_write_fnv': after_matches_last_write,
            'trailing_incomplete_read_allowed': trailing_incomplete_read,
            'filesystem_mount_verified': False,
            'fresh_process_readback_verified': False,
            'power_loss_durability_verified': False,
            'errors': errors,
            'suppressed_errors': suppressed_errors,
        }


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--uart', required=True, type=Path)
    parser.add_argument('--before', required=True, type=Path)
    parser.add_argument('--after', required=True, type=Path)
    parser.add_argument('--writable-first-lba', required=True, type=int)
    parser.add_argument('--writable-block-count', required=True, type=int)
    options = parser.parse_args()
    try:
        result = check(options.uart, options.before, options.after,
                       options.writable_first_lba, options.writable_block_count)
    except (OSError, ValueError) as error:
        result = {'schema_version': 1, 'passed': False, 'error': str(error)}
    print(json.dumps(result, indent=2))
    sys.exit(0 if result['passed'] else 1)
