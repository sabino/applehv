"""Share identical image extents without discarding paths or file metadata."""
from __future__ import annotations

import fcntl
import hashlib
import os
from pathlib import Path
import stat
import struct
import tempfile
from contextlib import ExitStack

FICLONE = 0x40049409
FIDEDUPERANGE = 0xC0189436


def digest(path: Path) -> str:
    result = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(8 * 1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def regular_work_file(root: Path, name: str) -> Path:
    """Reject links, traversal, devices and files outside this work directory."""
    root = root.resolve()
    relative = Path(name)
    if (relative.is_absolute() or '..' in relative.parts or
            not relative.parts or relative.parts[0] != 'work'):
        raise ValueError('expected a relative path beneath work/')
    path = root
    for part in relative.parts:
        path = path / part
        if path.is_symlink():
            raise ValueError('symbolic links are not eligible')
    metadata = path.stat()
    if not stat.S_ISREG(metadata.st_mode) or metadata.st_nlink != 1:
        raise ValueError('expected a regular file with one link')
    return path


def identity(metadata: os.stat_result) -> tuple:
    return (metadata.st_dev, metadata.st_ino, metadata.st_size,
            metadata.st_mtime_ns, metadata.st_ctime_ns)


def range_digest(file, offset: int, length: int) -> str:
    result = hashlib.sha256()
    file.seek(offset)
    remaining = length
    while remaining:
        block = file.read(min(8 * 1024 * 1024, remaining))
        if not block:
            raise ValueError('short range read')
        result.update(block)
        remaining -= len(block)
    return result.hexdigest()


def dedupe_identical_range(root: Path, source_name: str, target_name: str,
                           source_offset: int, target_offset: int,
                           length: int, expected_sha256: str, *, ioctl=None,
                           verified_source_range=None) -> dict:
    """Share an identical range using the kernel's byte-comparing dedupe ABI.

    Unlike cloning, FIDEDUPERANGE refuses different bytes. Paths and inodes
    remain intact. Hash candidates are rechecked before requesting sharing.
    """
    source = regular_work_file(root, source_name)
    target = regular_work_file(root, target_name)
    if (length <= 0 or any(value < 0 or value % 4096
                           for value in (source_offset, target_offset, length))):
        raise ValueError('dedupe ranges must be positive and aligned to 4096 bytes')
    if (len(expected_sha256) != 64 or
            any(c not in '0123456789abcdef' for c in expected_sha256)):
        raise ValueError('expected a complete range SHA-256')
    before_source, before_target = source.stat(), target.stat()
    if (before_source.st_dev != before_target.st_dev or
            source_offset + length > before_source.st_size or
            target_offset + length > before_target.st_size):
        raise ValueError('dedupe requires bounded ranges on the same filesystem')
    if source == target and max(source_offset, target_offset) < min(
            source_offset + length, target_offset + length):
        raise ValueError('overlapping ranges are not eligible')
    with source.open('rb') as left, target.open('r+b') as right:
        if (identity(os.fstat(left.fileno())) != identity(before_source) or
                identity(os.fstat(right.fileno())) != identity(before_target)):
            raise ValueError('input changed before range verification')
        if verified_source_range is None:
            if (range_digest(left, source_offset, length) != expected_sha256 or
                    range_digest(right, target_offset, length) != expected_sha256):
                raise ValueError('range digest mismatch')
        else:
            record = verified_source_range
            # Repeated identical ranges may reuse a freshly computed source
            # hash only for its exact unchanged file and bounds. The kernel
            # still compares every target byte; its result is rehashed below.
            if (record.get('hash_status') != 'fresh range SHA-256' or
                    tuple(record.get('identity', ())) != identity(before_source) or
                    record.get('source') != source_name or
                    record.get('offset') != source_offset or
                    record.get('length') != length or
                    record.get('sha256') != expected_sha256):
                raise ValueError('stale or unverified source range receipt')
        if (identity(source.stat()) != identity(before_source) or
                identity(target.stat()) != identity(before_target)):
            raise ValueError('input changed before kernel dedupe')
        request = bytearray(struct.pack('<QQHHIqQQiI', source_offset, length,
                                       1, 0, 0, right.fileno(), target_offset,
                                       0, 0, 0))
        if ioctl is None:
            fcntl.ioctl(left.fileno(), FIDEDUPERANGE, request, True)
        else:
            ioctl(left.fileno(), FIDEDUPERANGE, request, True)
        _, _, shared, status, _ = struct.unpack_from('<qQQiI', request, 24)
        if status != 0:
            raise ValueError('kernel refused range dedupe: ' + str(status))
        if shared > length:
            raise ValueError('invalid kernel dedupe receipt')
        right.flush()
        os.fsync(right.fileno())
        if range_digest(right, target_offset, length) != expected_sha256:
            raise ValueError('range changed after kernel dedupe')
    after = target.stat()
    if (after.st_ino != before_target.st_ino or
            after.st_size != before_target.st_size or
            after.st_mode != before_target.st_mode or
            after.st_uid != before_target.st_uid or
            after.st_gid != before_target.st_gid or
            after.st_mtime_ns != before_target.st_mtime_ns):
        raise ValueError('dedupe changed file metadata')
    return {'source': source_name, 'target': target_name,
            'source_offset': source_offset, 'target_offset': target_offset,
            'length': length, 'range_sha256': expected_sha256,
            'kernel_verified': True, 'bytes_deduped': shared,
            'paths_retained': True, 'inode_preserved': True,
            'source_range_digest_cached': verified_source_range is not None,
            'target_range_digest_rechecked': True}


def dedupe_identical_ranges(root: Path, source_name: str, source_offset: int,
                            length: int, expected_sha256: str,
                            destinations: list[tuple[str, int]], *, ioctl=None,
                            verified_source_range=None) -> list[dict]:
    """Share one verified source with at most 64 bounded destination ranges.

    The kernel compares each destination separately. Each result is rehashed,
    and every file retains its inode, size, permissions and mtime. A batch
    limits flushes to one per target file; it never permits extra paths.
    """
    if not 1 <= len(destinations) <= 64:
        raise ValueError('expected one to 64 destinations')
    if (length <= 0 or source_offset < 0 or
            source_offset % 4096 or length % 4096):
        raise ValueError('dedupe ranges must be positive and aligned to 4096 bytes')
    if (len(expected_sha256) != 64 or
            any(c not in '0123456789abcdef' for c in expected_sha256)):
        raise ValueError('expected a complete range SHA-256')
    source = regular_work_file(root, source_name)
    before_source = source.stat()
    if source_offset + length > before_source.st_size:
        raise ValueError('source range exceeds file')
    paths, before, offsets = {}, {}, {}
    for name, offset in destinations:
        if offset < 0 or offset % 4096:
            raise ValueError('unaligned destination')
        target = regular_work_file(root, name)
        metadata = target.stat()
        if (metadata.st_dev != before_source.st_dev or
                offset + length > metadata.st_size):
            raise ValueError('destination range exceeds file or filesystem')
        if source == target and max(source_offset, offset) < min(
                source_offset + length, offset + length):
            raise ValueError('overlapping source range')
        paths[name], before[name] = target, metadata
        offsets.setdefault(name, []).append(offset)
    for values in offsets.values():
        ordered = sorted(values)
        if any(a + length > b for a, b in zip(ordered, ordered[1:])):
            raise ValueError('overlapping destination ranges')
    with ExitStack() as stack:
        left = stack.enter_context(source.open('rb'))
        streams = {name: stack.enter_context(path.open('r+b'))
                   for name, path in paths.items()}
        if identity(os.fstat(left.fileno())) != identity(before_source):
            raise ValueError('source changed before verification')
        for name, stream in streams.items():
            if identity(os.fstat(stream.fileno())) != identity(before[name]):
                raise ValueError('target changed before verification')
        if verified_source_range is None:
            if range_digest(left, source_offset, length) != expected_sha256:
                raise ValueError('source range digest mismatch')
        else:
            proof = verified_source_range
            if (proof.get('hash_status') != 'fresh range SHA-256' or
                    tuple(proof.get('identity', ())) != identity(before_source) or
                    proof.get('source') != source_name or
                    proof.get('offset') != source_offset or
                    proof.get('length') != length or
                    proof.get('sha256') != expected_sha256):
                raise ValueError('stale or unverified source range receipt')
        if identity(source.stat()) != identity(before_source):
            raise ValueError('source changed before kernel dedupe')
        for name, path in paths.items():
            if identity(path.stat()) != identity(before[name]):
                raise ValueError('target changed before kernel dedupe')
        request = bytearray(struct.pack('<QQHHI', source_offset, length,
                                       len(destinations), 0, 0))
        for name, offset in destinations:
            request += struct.pack('<qQQiI', streams[name].fileno(), offset, 0, 0, 0)
        if ioctl is None:
            fcntl.ioctl(left.fileno(), FIDEDUPERANGE, request, True)
        else:
            ioctl(left.fileno(), FIDEDUPERANGE, request, True)
        results = []
        for index, (name, offset) in enumerate(destinations):
            _, _, shared, status, _ = struct.unpack_from('<qQQiI', request,
                                                        24 + index * 32)
            if status != 0 or shared > length:
                raise ValueError('kernel refused batch range dedupe: ' + str(status))
            results.append({'source': source_name, 'target': name,
                            'source_offset': source_offset, 'target_offset': offset,
                            'length': length, 'range_sha256': expected_sha256,
                            'kernel_verified': True, 'bytes_deduped': shared,
                            'paths_retained': True, 'inode_preserved': True,
                            'source_range_digest_cached': verified_source_range is not None,
                            'target_range_digest_rechecked': True,
                            'destinations_per_ioctl': len(destinations)})
        for stream in streams.values():
            stream.flush()
            os.fsync(stream.fileno())
        for name, offset in destinations:
            if range_digest(streams[name], offset, length) != expected_sha256:
                raise ValueError('range changed after kernel batch dedupe')
    for name, path in paths.items():
        after, original = path.stat(), before[name]
        if (after.st_ino != original.st_ino or after.st_size != original.st_size or
                after.st_mode != original.st_mode or after.st_uid != original.st_uid or
                after.st_gid != original.st_gid or after.st_mtime_ns != original.st_mtime_ns):
            raise ValueError('batch dedupe changed file metadata')
    return results


def same_bytes(source: Path, target: Path) -> bool:
    """Compare every logical byte, skipping only ranges that are holes in both."""
    size = source.stat().st_size
    if size != target.stat().st_size:
        return False
    with source.open('rb', buffering=0) as left, target.open('rb', buffering=0) as right:
        ranges = []
        for file in (left, right):
            position = 0
            while position < size:
                try:
                    start = os.lseek(file.fileno(), position, os.SEEK_DATA)
                    end = min(size, os.lseek(file.fileno(), start, os.SEEK_HOLE))
                except OSError as error:
                    if error.errno == 6:  # ENXIO: no further data.
                        break
                    if error.errno in (22, 95):  # Unsupported hole query.
                        ranges = [(0, size)]
                        position = size
                        break
                    raise
                if end <= start:
                    raise ValueError('invalid sparse-file extent')
                ranges.append((start, end))
                position = end
        merged = []
        for start, end in sorted(ranges):
            if merged and start <= merged[-1][1]:
                merged[-1] = (merged[-1][0], max(end, merged[-1][1]))
            else:
                merged.append((start, end))
        for start, end in merged:
            left.seek(start)
            right.seek(start)
            while start < end:
                count = min(8 * 1024 * 1024, end - start)
                a, b = left.read(count), right.read(count)
                if len(a) != count or len(b) != count:
                    raise ValueError('short comparison read')
                if a != b:
                    return False
                start += count
    return True


def reflink_identical(root: Path, source_name: str, target_name: str,
                     expected_sha256: str, *, clone=None,
                     verified_source_record=None) -> dict:
    """Verify both full files, clone on Btrfs, then replace only the target.

    An unsupported reflink, a stale input or a failed verification leaves the
    target intact. No fallback to an ordinary copy or a hard link is allowed.
    Call only between trials, after both paths have been admitted by retention.
    """
    source = regular_work_file(root, source_name)
    target = regular_work_file(root, target_name)
    if source == target:
        raise ValueError('source and target must differ')
    if len(expected_sha256) != 64 or any(c not in '0123456789abcdef' for c in expected_sha256):
        raise ValueError('expected a complete SHA-256')
    source_stat, target_stat = source.stat(), target.stat()
    if (source_stat.st_dev != target_stat.st_dev or
            source_stat.st_size != target_stat.st_size):
        raise ValueError('reflink requires equal sizes on the same filesystem')
    if (target_stat.st_uid != os.geteuid() or
            target_stat.st_gid not in {os.getegid(), *os.getgroups()}):
        raise ValueError('cannot preserve target ownership without privileges')
    # An approved inventory can reuse a freshly verified full digest only while
    # inode, size, mtime and ctime still match. Recorded historical claims alone
    # do not qualify. Exact sparse comparisons still verify target and clone.
    if verified_source_record is not None:
        record = verified_source_record
        token = tuple(record[key] for key in ('device', 'inode', 'size', 'mtime_ns', 'ctime_ns'))
        status = record.get('hash_status', '')
        verified = (status.startswith('fresh standard full-file') or
                    status.startswith('whole-file digest via complete') or
                    status.startswith('whole-file digest via equal size and complete'))
        if (token != identity(source_stat) or record['sha256'] != expected_sha256 or
                not verified):
            raise ValueError('stale or unverified source hash receipt')
    elif digest(source) != expected_sha256:
        raise ValueError('whole-file digest mismatch: ' + str(source))
    if not same_bytes(source, target):
        raise ValueError('whole-file digest mismatch: ' + str(target))
    if (identity(source.stat()) != identity(source_stat) or
            identity(target.stat()) != identity(target_stat)):
        raise ValueError('input changed during verification')
    attributes = {name: os.getxattr(target, name, follow_symlinks=False)
                  for name in os.listxattr(target, follow_symlinks=False)}
    descriptor, name = tempfile.mkstemp(prefix='.ahv-reflink-', dir=target.parent)
    temporary = Path(name)
    try:
        with source.open('rb') as source_file:
            if identity(os.fstat(source_file.fileno())) != identity(source_stat):
                raise ValueError('source changed before clone')
            if clone is None:
                fcntl.ioctl(descriptor, FICLONE, source_file.fileno())
            else:
                clone(source_file.fileno(), descriptor)
        if not same_bytes(source, temporary):
            raise ValueError('reflink verification failed')
        os.fchown(descriptor, target_stat.st_uid, target_stat.st_gid)
        for attribute in os.listxattr(temporary, follow_symlinks=False):
            if attribute not in attributes:
                os.removexattr(temporary, attribute, follow_symlinks=False)
        for attribute, value in attributes.items():
            os.setxattr(temporary, attribute, value, follow_symlinks=False)
        os.fchmod(descriptor, stat.S_IMODE(target_stat.st_mode))
        os.utime(temporary, ns=(target_stat.st_atime_ns, target_stat.st_mtime_ns))
        os.fsync(descriptor)
        if (identity(source.stat()) != identity(source_stat) or
                identity(target.stat()) != identity(target_stat)):
            raise ValueError('input changed before atomic replacement')
        os.replace(temporary, target)
        directory = os.open(target.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    finally:
        os.close(descriptor)
        temporary.unlink(missing_ok=True)
    return {'source': source_name, 'target': target_name,
            'sha256': expected_sha256, 'bytes': target_stat.st_size,
            'atomic_replace': True, 'paths_retained': True,
            'mtime_preserved': True, 'reflink_required': True}
