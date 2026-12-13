import io
from pathlib import Path
import tarfile
import tempfile
import unittest

try:
    from PIL import Image
except ImportError:
    Image = None
from scripts.seed_pinephone_camera_roll import fixture_images, write_fixture_tar, SIZES


@unittest.skipUnless(Image is not None, 'optional Pillow fixture generator unavailable')
class CameraRollFixtureTests(unittest.TestCase):
    def test_baseline_jpeg_and_preview_dimensions(self):
        for name, data in fixture_images().items():
            with Image.open(io.BytesIO(data)) as image:
                self.assertEqual(image.format, 'JPEG')
                self.assertEqual(image.size, SIZES[name.rsplit('.', 1)[1]])
                self.assertEqual(image.getexif()[274], 1)
                self.assertFalse(image.info.get('progressive', False))

    def test_mobile_owned_tar_has_only_dcf_fixture_and_refuses_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'fixture.tar'
            images = fixture_images()
            write_fixture_tar(path, images)
            with tarfile.open(path) as archive:
                members = archive.getmembers()
                self.assertEqual(len(members), 5)
                for item in members:
                    self.assertTrue(item.name.startswith('mobile/Media/DCIM'))
                    self.assertEqual((item.uid, item.gid), (501, 501))
                    self.assertEqual(item.mode, 0o755 if item.isdir() else 0o644)
                    if item.isfile():
                        self.assertEqual(archive.extractfile(item).read(), images[Path(item.name).name])
            with self.assertRaises(FileExistsError):
                write_fixture_tar(path, images)
