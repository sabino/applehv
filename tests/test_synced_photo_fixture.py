"""Synthetic isolation checks; real Photo DB readback uses external libgpod."""
from pathlib import Path
import tarfile
import tempfile
import unittest
from scripts.seed_pinephone_synced_photos import fixture_files, write_fixture_tar, THUMB_SIZES


class SyncedPhotoFixtureTest(unittest.TestCase):
    def test_restricts_paths_lengths_and_symlinks(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / 'Thumbs').mkdir()
            (root / 'Photo Database').write_bytes(b'mhfd' + bytes(124))
            for name, size in THUMB_SIZES.items():
                (root / 'Thumbs' / name).write_bytes(bytes(size))
            files = fixture_files(root)
            archive = root.parent / (root.name + '.tar')
            try:
                write_fixture_tar(archive, files)
                with tarfile.open(archive) as tar:
                    self.assertEqual(len(tar.getmembers()), 7)
                    for item in tar.getmembers():
                        self.assertTrue(item.name.startswith('mobile/Media/Photos'))
                        self.assertEqual((item.uid, item.gid), (501, 501))
                with self.assertRaises(FileExistsError):
                    write_fixture_tar(archive, files)
            finally:
                archive.unlink(missing_ok=True)
            extra = root / 'extra'; extra.write_text('unrelated data')
            with self.assertRaises(ValueError): fixture_files(root)
            extra.unlink()
            target = root / 'Thumbs/F3004_1.ithmb'
            target.write_bytes(b'wrong')
            with self.assertRaises(ValueError): fixture_files(root)
            target.unlink(); target.symlink_to(root / 'Photo Database')
            with self.assertRaises(ValueError): fixture_files(root)
