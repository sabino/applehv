import plistlib
from pathlib import Path
import stat
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
from scripts.seed_pinephone_screenshot_preference import (
    CAMERA_ROLL_DIRECTORIES, PREFERENCE, camera_roll_plan,
    directory_attributes, enable_preference, preference_archive,
)


class ScreenshotPreferenceTest(unittest.TestCase):
    def test_single_preference_preserves_user_settings(self):
        original = {'SBAutoLockTime': -1, 'SBAutoDimTime': -1, 'custom': [1, 'text']}
        for fmt in (plistlib.FMT_BINARY, plistlib.FMT_XML):
            encoded = enable_preference(plistlib.dumps(original, fmt=fmt))
            self.assertEqual(encoded.startswith(b'bplist00'), fmt == plistlib.FMT_BINARY)
            result = plistlib.loads(encoded)
            self.assertEqual(result, dict(original, SBMobileScreenshotr=True))
            self.assertEqual(plistlib.loads(enable_preference(plistlib.dumps(result))), result)
        with self.assertRaises(ValueError):
            enable_preference(plistlib.dumps([]))

    def test_directory_metadata_rejects_files_and_symlinks(self):
        listing = b'DCIM:\n040700 501 501 0 9/30/2026 12:00 .MISC\n'
        self.assertEqual(directory_attributes(listing, '.MISC'),
                         (stat.S_IFDIR | 0o700, 501, 501))
        self.assertIsNone(directory_attributes(listing, '999APPLE'))
        for mode in (b'100644', b'120755'):
            with self.assertRaises(ValueError):
                directory_attributes(listing.replace(b'040700', mode), '.MISC')

    def test_existing_private_dcim_permissions_and_contents_are_preserved(self):
        listings = {
            'root': b'root:\n040755 0 0 1 9/30/2026 12:00 Library\n',
            'mobile': b'mobile:\n040755 501 501 1 9/30/2026 12:00 Media\n',
            'mobile/Media': b'Media:\n040700 501 501 1 9/30/2026 12:00 DCIM\n',
        }
        def fake_run(tool, image, command, path):
            self.assertEqual(command, 'ls')
            return SimpleNamespace(stdout=listings.get(path, b'No such file or directory\n'))
        with patch('scripts.seed_pinephone_screenshot_preference.run', fake_run):
            created, existing = camera_roll_plan(Path('synthetic.hfs'))
        self.assertEqual(existing, [('mobile/Media', 0o755), ('mobile/Media/DCIM', 0o700)])
        self.assertEqual(created, [(p, m) for p, m in CAMERA_ROLL_DIRECTORIES
                                   if p not in ('mobile/Media', 'mobile/Media/DCIM')])
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'seed.tar'
            preference = enable_preference(plistlib.dumps({'unrelated': 'kept'},
                                                           fmt=plistlib.FMT_BINARY))
            preference_archive(path, preference, created)
            with tarfile.open(path) as archive:
                members = archive.getmembers()
                self.assertEqual([m.name for m in members], [p for p, _ in created] + [PREFERENCE])
                self.assertTrue(all((m.uid, m.gid) == (501, 501) for m in members))
                self.assertTrue(all(m.isdir() for m in members[:-1]))
                self.assertTrue(members[-1].isfile())
                self.assertEqual(members[-1].mode, 0o600)
                self.assertEqual(archive.extractfile(PREFERENCE).read(), preference)
            with self.assertRaises(FileExistsError):
                preference_archive(path, preference, created)
        listings['mobile/Media'] = listings['mobile/Media'].replace(b'501 501', b'0 0')
        with patch('scripts.seed_pinephone_screenshot_preference.run', fake_run):
            with self.assertRaises(ValueError):
                camera_roll_plan(Path('synthetic.hfs'))
