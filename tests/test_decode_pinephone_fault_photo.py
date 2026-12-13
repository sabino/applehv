"""Perspective and rejection controls using original synthetic pixels only."""

import unittest

from scripts.decode_pinephone_fault_photo import decode, point


WORDS = (0x13579BDF, 0x2468ACE0, 0x00000005, 0xA5C39E71)
ROWS = (112, 176, 240, 304)


class ProjectedFrame:
    """A camera raster backed by an independent inverse projective mapping."""

    width = 800
    height = 650

    def __init__(self, ambiguous_bit=None):
        self.ambiguous_bit = ambiguous_bit

    def load(self):
        return self

    def __getitem__(self, pixel):
        x, y = pixel
        # Camera coordinates are projective functions of normalized guest u,v:
        # X=(470+80u+170v)/(1+.18u+.25v),
        # Y=(530-430u+30v)/(1+.18u+.25v).
        # Solve two linear equations for u,v here, independent of the decoder.
        a, b, c = 80 - .18*x, 170 - .25*x, x - 470
        d, e, f = -430 - .18*y, 30 - .25*y, y - 530
        determinant = a*e-b*d
        u = (c*e-b*f)/determinant
        v = (a*f-c*d)/determinant
        gx, gy = 720*u, 352*v
        if not (0 <= gx < 720 and 0 <= gy < 352):
            return (5, 5, 5)
        if any(row <= gy < row + 16 for row in (16, 48, 80)):
            return (190, 190, 190)
        for row, word in zip(ROWS, WORDS):
            for bit in range(32):
                left = 44 + 20*bit
                if left <= gx < left + 12:
                    if row == 112 and bit == self.ambiguous_bit and row <= gy < row + 32:
                        return (18, 18, 18)
                    top = row + (1 if word & (1 << bit) else 21)
                    if top <= gy < top + 10:
                        return (190, 190, 190)
        return (18, 18, 18)


def projected_corners():
    return ((470, 530),
            ((470+80)/(1+.18), (530-430)/(1+.18)),
            ((470+170)/(1+.25), (530+30)/(1+.25)),
            ((470+80+170)/(1+.18+.25), (530-430+30)/(1+.18+.25)))


class PhotoDecoderTest(unittest.TestCase):
    def test_projective_camera_frame_decodes_all_words(self):
        corners = projected_corners()
        for (x, y), expected in zip(((0, 0), (720, 0), (0, 352), (720, 352)), corners):
            px, py = point(corners, x, y)
            self.assertAlmostEqual(px, expected[0])
            self.assertAlmostEqual(py, expected[1])
        result = decode(ProjectedFrame(), corners, 15)
        self.assertTrue(result["accepted_data_abort"])
        self.assertEqual(result["class"]["number"], 3)
        self.assertEqual(tuple(int(result["fields"][name]["value"], 16)
                               for name in ("fault_pc", "dfar", "dfsr", "sync")), WORDS)
        self.assertGreaterEqual(min(result["fields"][name]["min_abs_margin"]
                                    for name in ("fault_pc", "dfar", "dfsr", "sync")), 15)

    def test_ambiguous_cell_rejected_even_if_other_words_decode(self):
        result = decode(ProjectedFrame(ambiguous_bit=9), projected_corners(), 15)
        self.assertFalse(result["accepted"])
        self.assertIn(9, result["fields"]["fault_pc"]["uncertain_bits"])
        self.assertTrue(result["checks"]["sync_matches"])

    def test_invalid_geometry_and_margin_rejected(self):
        with self.assertRaisesRegex(ValueError, "degenerate"):
            point(((0, 0),)*4, 10, 10)
        with self.assertRaisesRegex(ValueError, "min_margin"):
            decode(ProjectedFrame(), projected_corners(), 0)


if __name__ == "__main__":
    unittest.main()
