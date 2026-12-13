"""Original synthetic screenshot extraction controls; no firmware inputs."""
import io
import unittest
from scripts.extract_pinephone_screenshots import screenshot_names, png_image


try:
    from PIL import Image
except ImportError:
    Image = None


class ScreenshotExtractionTest(unittest.TestCase):
    def test_only_stock_regular_filenames(self):
        listing = (b'999APPLE:\n100644 501 501 900 9/30/2026 12:00 IMG_0001.TIF\n'
                   b'100644 501 501 900 9/30/2026 12:00 IMG_0001.THM\n'
                   b'040755 501 501 0 9/30/2026 12:00 IMG_0002.TIF\n'
                   b'100644 501 501 900 9/30/2026 12:00 ../IMG_0003.TIF\n')
        self.assertEqual(screenshot_names(listing), ['IMG_0001.TIF'])

    @unittest.skipUnless(Image is not None, 'optional Pillow unavailable')
    def test_original_tiff_pixels_survive_png_conversion(self):
        from PIL import Image
        image = Image.new('RGB', (320, 480), '#2185a3')
        source = io.BytesIO()
        image.save(source, format='TIFF')
        png, size = png_image(source.getvalue())
        self.assertEqual(size, (320, 480))
        with Image.open(io.BytesIO(png)) as output:
            self.assertEqual(output.format, 'PNG')
            self.assertEqual(output.tobytes(), image.tobytes())
        source = io.BytesIO()
        image.save(source, format='JPEG')
        with self.assertRaises(ValueError):
            png_image(source.getvalue())
