"""Synthetic controls for optical barcode sampling."""

import unittest

from scripts.decode_pinephone_camera_barcodes import decode_word


class SyntheticFrame:
    size = (800, 600)

    def __init__(self, word: int, x_base: float) -> None:
        self.word = word
        self.x_base = x_base

    def getpixel(self, point: tuple[int, int]) -> tuple[int, int, int]:
        x, y = point
        for bit in range(32):
            center_y = round(458 - 13.4 * bit + 0.035 * bit * bit)
            center_x = round(self.x_base - 0.03 * center_y)
            if abs(x - center_x) <= 2 and abs(y - center_y) <= 2:
                if x == center_x - 1 and y == center_y - 1:
                    return (255, 255, 255)  # one hot pixel in every cell
                return (244, 248, 250) if self.word & (1 << bit) else (120, 132, 140)
        return (120, 132, 140)


class BarcodeDecodeTest(unittest.TestCase):
    def test_word_and_complement_with_single_pixel_noise(self) -> None:
        for word in (0x70, 0xFFFFFF8F, 0xFFFF8021, 0x0, 0xFFFFFFFF):
            with self.subTest(word=word):
                got, samples = decode_word(SyntheticFrame(word, 622), 622)
                self.assertEqual(got, word)
                self.assertEqual(len(samples), 32)

    def test_rejects_out_of_frame_and_invalid_threshold(self) -> None:
        image = SyntheticFrame(0, 622)
        with self.assertRaisesRegex(ValueError, "outside the frame"):
            decode_word(image, 2)
        with self.assertRaisesRegex(ValueError, "threshold"):
            decode_word(image, 622, threshold=256)


if __name__ == "__main__":
    unittest.main()
