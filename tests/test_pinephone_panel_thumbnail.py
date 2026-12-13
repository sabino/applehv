"""Synthetic checks for the UART panel-thumbnail transport."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from decode_pinephone_panel_thumbnail import decode


def capture(rows=120, swap=False):
    lines = ["AppleHV thumbnail begin frame=4 width=80 height=120 rgb332"]
    for index in range(rows):
        sample = "e0" if index == 0 else "03"
        number = 2 if swap and index == 1 else index
        lines.append(f"AHVTH{number}:{sample * 80}")
    lines.append("AppleHV thumbnail end frame=4")
    return ("\r\n".join(lines) + "\r\n").encode()


class PanelThumbnailTests(unittest.TestCase):
    def test_decodes_rgb332_endpoints_and_dimensions(self):
        image = decode(capture())
        header = b"P6\n80 120\n255\n"
        self.assertTrue(image.startswith(header))
        self.assertEqual(len(image), len(header) + 80 * 120 * 3)
        self.assertEqual(image[len(header):len(header) + 3], bytes((255, 0, 0)))
        self.assertEqual(image[len(header) + 80 * 3:len(header) + 80 * 3 + 3],
                         bytes((0, 0, 255)))

    def test_rejects_missing_or_out_of_order_rows(self):
        with self.assertRaises(ValueError):
            decode(capture(rows=119))
        with self.assertRaises(ValueError):
            decode(capture(swap=True))

    def test_rejects_incomplete_capture(self):
        with self.assertRaises(ValueError):
            decode(capture().replace(b"AppleHV thumbnail end frame=4", b""))


if __name__ == "__main__":
    unittest.main()
