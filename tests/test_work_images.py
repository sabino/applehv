import errno
import hashlib
import os
from pathlib import Path
import tempfile
import struct
import unittest

from applehv.work_images import (FIDEDUPERANGE, dedupe_identical_range, dedupe_identical_ranges, digest, identity,
                                 reflink_identical, regular_work_file, same_bytes)


class WorkImageTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        (self.root / 'work').mkdir()
        self.source = self.root / 'work/source.img'
        self.target = self.root / 'work/target.img'
        self.source.write_bytes(b'original evidence\0' * 4096)
        self.target.write_bytes(self.source.read_bytes())
        self.sha = digest(self.source)

    def run_clone(self, clone):
        return reflink_identical(self.root, 'work/source.img', 'work/target.img',
                                 self.sha, clone=clone)

    @staticmethod
    def copy_fixture(source, target):
        while block := os.read(source, 8192):
            os.write(target, block)

    def test_range_sharing_preserves_different_surrounding_evidence(self):
        common = b's' * 4096
        self.source.write_bytes(b'a' * 4096 + common + b'b' * 4096)
        self.target.write_bytes(b'c' * 8192 + common + b'd' * 4096)
        before = self.target.stat()
        content = self.target.read_bytes()

        def kernel_fixture(fd, command, request, mutate):
            self.assertEqual(command, FIDEDUPERANGE)
            self.assertTrue(mutate)
            offset, length, count, reserved1, reserved2 = struct.unpack_from(
                '<QQHHI', request)
            destination, destination_offset, _, _, _ = struct.unpack_from(
                '<qQQiI', request, 24)
            self.assertEqual((count, reserved1, reserved2), (1, 0, 0))
            self.assertEqual(os.pread(fd, length, offset),
                             os.pread(destination, length, destination_offset))
            struct.pack_into('<Qi', request, 40, length, 0)

        result = dedupe_identical_range(
            self.root, 'work/source.img', 'work/target.img', 4096, 8192, 4096,
            hashlib.sha256(common).hexdigest(), ioctl=kernel_fixture)
        self.assertTrue(result['kernel_verified'])
        self.assertEqual(self.target.read_bytes(), content)
        self.assertEqual(self.target.stat().st_ino, before.st_ino)
        self.assertEqual(self.target.stat().st_mtime_ns, before.st_mtime_ns)

    def test_different_range_never_requests_kernel_sharing(self):
        self.target.write_bytes(b'x' * self.source.stat().st_size)
        before = self.target.read_bytes()
        with self.assertRaisesRegex(ValueError, 'range digest mismatch'):
            dedupe_identical_range(
                self.root, 'work/source.img', 'work/target.img', 0, 0, 4096,
                hashlib.sha256(self.source.read_bytes()[:4096]).hexdigest(),
                ioctl=lambda *_: self.fail('kernel sharing called'))
        self.assertEqual(self.target.read_bytes(), before)

    def source_range_receipt(self):
        return {'hash_status': 'fresh range SHA-256',
                'identity': identity(self.source.stat()), 'source': 'work/source.img',
                'offset': 0, 'length': 4096,
                'sha256': hashlib.sha256(self.source.read_bytes()[:4096]).hexdigest()}

    def test_cached_range_still_requires_kernel_byte_comparison(self):
        receipt = self.source_range_receipt()
        self.target.write_bytes(b'x' * self.target.stat().st_size)
        before = self.target.read_bytes()
        called = []

        def compare(fd, command, request, mutate):
            destination = struct.unpack_from('<q', request, 24)[0]
            called.append(command)
            self.assertNotEqual(os.pread(fd, 4096, 0),
                                os.pread(destination, 4096, 0))
            struct.pack_into('<Qi', request, 40, 0, 1)

        with self.assertRaisesRegex(ValueError, 'kernel refused'):
            dedupe_identical_range(
                self.root, 'work/source.img', 'work/target.img', 0, 0, 4096,
                receipt['sha256'], ioctl=compare, verified_source_range=receipt)
        self.assertEqual(called, [FIDEDUPERANGE])
        self.assertEqual(self.target.read_bytes(), before)

    def test_cached_range_rejects_changed_source_and_wrong_bounds(self):
        receipt = self.source_range_receipt()
        wrong = dict(receipt, offset=4096)
        for record in (wrong, dict(receipt, hash_status='recorded range SHA-256')):
            with self.assertRaisesRegex(ValueError, 'source range receipt'):
                dedupe_identical_range(
                    self.root, 'work/source.img', 'work/target.img', 0, 0, 4096,
                    receipt['sha256'], ioctl=lambda *_: self.fail('kernel called'),
                    verified_source_range=record)
        self.source.write_bytes(b'z' * self.source.stat().st_size)
        with self.assertRaisesRegex(ValueError, 'source range receipt'):
            dedupe_identical_range(
                self.root, 'work/source.img', 'work/target.img', 0, 0, 4096,
                receipt['sha256'], ioctl=lambda *_: self.fail('kernel called'),
                verified_source_range=receipt)

    def test_cached_range_rehashes_kernel_result(self):
        receipt = self.source_range_receipt()
        before = self.target.read_bytes()

        def bad_result(_fd, _command, request, _mutate):
            destination = struct.unpack_from('<q', request, 24)[0]
            os.pwrite(destination, b'corrupted synthetic result', 0)
            struct.pack_into('<Qi', request, 40, 4096, 0)

        with self.assertRaisesRegex(ValueError, 'range changed after kernel'):
            dedupe_identical_range(
                self.root, 'work/source.img', 'work/target.img', 0, 0, 4096,
                receipt['sha256'], ioctl=bad_result, verified_source_range=receipt)
        self.assertNotEqual(self.target.read_bytes(), before)

    def test_batch_kernel_compares_each_target_and_preserves_surroundings(self):
        common = b's' * 4096
        self.source.write_bytes(b'a' * 4096 + common + b'b' * 4096)
        self.target.write_bytes(b'c' * 4096 + common + b'd' * 4096 + common)
        before = self.target.read_bytes()

        def compare(fd, command, request, mutate):
            self.assertEqual(command, FIDEDUPERANGE)
            self.assertTrue(mutate)
            offset, length, count, _, _ = struct.unpack_from('<QQHHI', request)
            self.assertEqual((count, len(request)), (2, 88))
            for i in range(count):
                destination, target_offset, _, _, _ = struct.unpack_from(
                    '<qQQiI', request, 24 + i * 32)
                self.assertEqual(os.pread(fd, length, offset),
                                 os.pread(destination, length, target_offset))
                struct.pack_into('<Qi', request, 40 + i * 32, length, 0)

        results = dedupe_identical_ranges(
            self.root, 'work/source.img', 4096, 4096,
            hashlib.sha256(common).hexdigest(),
            [('work/target.img', 4096), ('work/target.img', 12288)], ioctl=compare)
        self.assertEqual(len(results), 2)
        self.assertEqual(self.target.read_bytes(), before)

    def test_batch_refuses_one_different_destination_without_changing_bytes(self):
        common = self.source.read_bytes()[:4096]
        self.target.write_bytes(common + b'x' * 4096)
        before = self.target.read_bytes()

        def compare(fd, _command, request, _mutate):
            for i in range(2):
                destination, offset, _, _, _ = struct.unpack_from('<qQQiI', request, 24 + i * 32)
                equal = os.pread(fd, 4096, 0) == os.pread(destination, 4096, offset)
                struct.pack_into('<Qi', request, 40 + i * 32, 4096 if equal else 0, 0 if equal else 1)

        with self.assertRaisesRegex(ValueError, 'kernel refused batch'):
            dedupe_identical_ranges(
                self.root, 'work/source.img', 0, 4096,
                hashlib.sha256(common).hexdigest(),
                [('work/target.img', 0), ('work/target.img', 4096)], ioctl=compare)
        self.assertEqual(self.target.read_bytes(), before)

    def test_batch_rejects_overlaps_and_excessive_requests(self):
        for destinations in ([('work/target.img', 0)] * 2,
                             [('work/source.img', 0)],
                             [('work/target.img', 0)] * 65):
            with self.subTest(destinations=len(destinations)), self.assertRaises(ValueError):
                dedupe_identical_ranges(
                    self.root, 'work/source.img', 0, 4096, self.sha,
                    destinations, ioctl=lambda *_: self.fail('kernel called'))

    def test_kernel_refusal_preserves_range_and_file(self):
        def refused(_fd, _command, request, _mutate):
            struct.pack_into('<Qi', request, 40, 0, 1)

        before = self.target.read_bytes()
        with self.assertRaisesRegex(ValueError, 'kernel refused'):
            dedupe_identical_range(
                self.root, 'work/source.img', 'work/target.img', 0, 0, 4096,
                hashlib.sha256(before[:4096]).hexdigest(), ioctl=refused)
        self.assertEqual(self.target.read_bytes(), before)

    def test_unaligned_or_out_of_bounds_ranges_are_rejected(self):
        for offset, length in ((1, 4096), (0, 4095), (0, 0), (0, 1024 * 1024)):
            with self.subTest(offset=offset, length=length), self.assertRaises(ValueError):
                dedupe_identical_range(
                    self.root, 'work/source.img', 'work/target.img', offset, 0,
                    length, self.sha, ioctl=lambda *_: self.fail('kernel called'))

    def test_atomic_replacement_preserves_payload_and_metadata(self):
        os.setxattr(self.target, 'user.ahv-test', b'evidence')
        self.target.chmod(0o440)
        os.utime(self.target, ns=(123456000000, 234567000000))
        before = self.target.stat()
        receipt = self.run_clone(self.copy_fixture)
        self.assertTrue(receipt['paths_retained'])
        self.assertEqual(digest(self.target), self.sha)
        self.assertEqual(digest(self.source), self.sha)
        after = self.target.stat()
        self.assertNotEqual(before.st_ino, after.st_ino)
        self.assertEqual(before.st_mode, after.st_mode)
        self.assertEqual(before.st_mtime_ns, after.st_mtime_ns)
        self.assertEqual(before.st_uid, after.st_uid)
        self.assertEqual(before.st_gid, after.st_gid)
        self.assertEqual(os.getxattr(self.target, 'user.ahv-test'), b'evidence')

    def test_digest_mismatch_never_calls_clone(self):
        self.target.write_bytes(b'x' * self.source.stat().st_size)
        before = self.target.stat().st_ino
        with self.assertRaisesRegex(ValueError, 'digest mismatch'):
            self.run_clone(lambda *_: self.fail('clone called'))
        self.assertEqual(self.target.stat().st_ino, before)
        self.assertEqual(self.target.read_bytes(), b'x' * self.source.stat().st_size)

    def test_unsupported_clone_preserves_original(self):
        def unsupported(*_):
            raise OSError(errno.EOPNOTSUPP, 'reflink unavailable')
        before = self.target.stat().st_ino
        with self.assertRaises(OSError):
            self.run_clone(unsupported)
        self.assertEqual(self.target.stat().st_ino, before)
        self.assertEqual(digest(self.target), self.sha)
        self.assertEqual(list((self.root / 'work').glob('.ahv-reflink-*')), [])

    def test_corrupt_clone_preserves_original(self):
        before = self.target.stat().st_ino
        with self.assertRaisesRegex(ValueError, 'verification failed'):
            self.run_clone(lambda _s, t: os.write(t, b'bad clone'))
        self.assertEqual(self.target.stat().st_ino, before)
        self.assertEqual(digest(self.target), self.sha)

    def test_links_and_escape_are_rejected(self):
        (self.root / 'work/link').symlink_to(self.root / 'work', target_is_directory=True)
        for name in ('../work/source.img', '/tmp/source.img', 'work/link/source.img'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                regular_work_file(self.root, name)
        os.link(self.source, self.root / 'work/hardlink.img')
        with self.assertRaises(ValueError):
            regular_work_file(self.root, 'work/source.img')

    def test_changed_target_before_replace_is_rejected(self):
        def change_target(source, destination):
            self.copy_fixture(source, destination)
            self.target.write_bytes(b'new evidence')
        with self.assertRaisesRegex(ValueError, 'input changed'):
            self.run_clone(change_target)
        self.assertEqual(self.target.read_bytes(), b'new evidence')

    def test_allocated_zeroes_equal_holes_but_nonzero_data_does_not(self):
        self.source.write_bytes(bytes(4 * 1024 * 1024))
        with self.target.open('wb') as file:
            file.truncate(self.source.stat().st_size)
        self.assertTrue(same_bytes(self.source, self.target))
        with self.source.open('r+b') as file:
            file.seek(2 * 1024 * 1024 + 7)
            file.write(b'changed')
        self.assertFalse(same_bytes(self.source, self.target))

    def test_cached_receipt_rejects_changed_source(self):
        metadata = self.source.stat()
        record = dict(zip(('device', 'inode', 'size', 'mtime_ns', 'ctime_ns'),
                          (metadata.st_dev, metadata.st_ino, metadata.st_size,
                           metadata.st_mtime_ns, metadata.st_ctime_ns)))
        record.update(sha256=self.sha, hash_status='fresh standard full-file digest')
        with self.source.open('r+b') as file:
            file.write(b'changed')
        with self.assertRaisesRegex(ValueError, 'stale or unverified'):
            reflink_identical(self.root, 'work/source.img', 'work/target.img', self.sha,
                              clone=self.copy_fixture, verified_source_record=record)
