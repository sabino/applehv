#!/usr/bin/env python3
"""Decode 32-bit scanout lanes from a calibrated sideways camera frame.

The geometry is specific to the 25 September 2026 Vimzo camera position.
Results are image-derived candidates, not reads from physical RAM. Pass new
geometry values if the camera or PinePhone moves.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from statistics import median
from typing import Protocol


class RGBImage(Protocol):
    size: tuple[int, int]

    def getpixel(self, point: tuple[int, int]) -> tuple[int, int, int]: ...


def decode_word(
    image: RGBImage,
    x_base: float,
    *,
    y_intercept: float = 458.0,
    y_linear: float = -13.4,
    y_quadratic: float = 0.035,
    x_slope: float = -0.03,
    threshold: int = 210,
) -> tuple[int, tuple[int, ...]]:
    """Return the lane word and the median dark-channel sample per bit."""
    if not 0 <= threshold <= 255:
        raise ValueError("threshold must be a byte value")
    width, height = image.size
    word = 0
    samples = []
    for bit in range(32):
        y = round(y_intercept + y_linear * bit + y_quadratic * bit * bit)
        x = round(x_base + x_slope * y)
        if not (1 <= x < width - 1 and 1 <= y < height - 1):
            raise ValueError(f"bit {bit} samples outside the frame")
        sample = int(
            median(
                min(image.getpixel((x + dx, y + dy)))
                for dx in (-1, 0, 1)
                for dy in (-1, 0, 1)
            )
        )
        samples.append(sample)
        if sample > threshold:
            word |= 1 << bit
    return word, tuple(samples)


def decode_file(path: Path, bases: tuple[float, ...]) -> dict[str, object]:
    try:
        from PIL import Image
    except ImportError as exc:
        raise SystemExit("Pillow is needed only to decode JPEG frames") from exc
    with Image.open(path) as source:
        image = source.convert("RGB")
        lanes = [decode_word(image, base) for base in bases]
    return {
        "path": str(path),
        "words": [f"0x{word:08x}" for word, _ in lanes],
        "minimum_threshold_margin": [
            min(abs(sample - 210) for sample in samples) for _, samples in lanes
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("frames", nargs="+", type=Path)
    parser.add_argument("--x-bases", nargs="+", type=float, default=(584, 622, 660))
    args = parser.parse_args()
    bases = tuple(args.x_bases)
    if not bases:
        parser.error("at least one x base is required")
    print(json.dumps([decode_file(path, bases) for path in args.frames], indent=2))


if __name__ == "__main__":
    main()
