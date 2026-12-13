#!/usr/bin/env python3
"""Decode a synthetic 720x352 fault barcode from a calibrated camera frame.

Corners are source-image x,y pairs for guest (0,0), (720,0), (0,352),
and (720,352), in that order. Projective sampling models the camera plane.
Report raw contrast margins. Accept only ordered class bars, separated cells,
and the exact fixed calibration word. This script reads an image, not a device.
"""
import argparse
import json
from pathlib import Path

WIDTH = 720
HEIGHT = 352
ROWS = (112, 176, 240, 304)


def point(corners, x, y):
    p00, p10, p01, p11 = corners
    x0, y0 = p00
    x1, y1 = p10
    x2, y2 = p11
    x3, y3 = p01
    dx1, dx2, dx3 = x1-x2, x3-x2, x0-x1+x2-x3
    dy1, dy2, dy3 = y1-y2, y3-y2, y0-y1+y2-y3
    denominator = dx1*dy2-dx2*dy1
    if denominator == 0:
        raise ValueError("degenerate panel quad")
    g = (dx3*dy2-dx2*dy3)/denominator
    h = (dx1*dy3-dx3*dy1)/denominator
    a, b = x1-x0+g*x1, x3-x0+h*x3
    d, e = y1-y0+g*y1, y3-y0+h*y3
    u, v = x/WIDTH, y/HEIGHT
    z = g*u+h*v+1
    if z == 0:
        raise ValueError("invalid projective panel quad")
    return ((a*u+b*v+x0)/z, (d*u+e*v+y0)/z)


def brightness(pixel):
    if isinstance(pixel, int):
        return pixel
    return (int(pixel[0]) + int(pixel[1]) + int(pixel[2])) / 3


def score(image, corners, x0, y0, width, height):
    pixels = image.load()
    total = 0
    samples = 0
    for gy in range(y0 + 2, y0 + height - 1, 2):
        for gx in range(x0 + 2, x0 + width - 1, 2):
            sx, sy = point(corners, gx, gy)
            ix, iy = round(sx), round(sy)
            if not (0 <= ix < image.width and 0 <= iy < image.height):
                raise ValueError(f"panel quad samples outside image at {(ix, iy)}")
            total += brightness(pixels[ix, iy])
            samples += 1
    return total / samples


def decode(image, corners, min_margin):
    if min_margin <= 0:
        raise ValueError("min_margin must be positive for a defensible decode")
    background = score(image, corners, 100, 100, 520, 8)
    class_margins = [round(score(image, corners, 100, row + 4, 520, 8) - background, 2)
                     for row in (16, 48, 80)]
    class_marks = [margin >= min_margin for margin in class_margins]
    class_count = sum(class_marks)
    class_order_valid = class_marks == [True] * class_count + [False] * (3 - class_count)
    fields = []
    for row in ROWS:
        word = 0
        margins = []
        for bit in range(32):
            x = 40 + 20 * bit + 4
            high = score(image, corners, x, row + 1, 12, 10)
            low = score(image, corners, x, row + 21, 12, 10)
            margin = high - low
            margins.append(round(margin, 2))
            if margin > 0:
                word |= 1 << bit
        fields.append({"value": f"0x{word:08x}",
                       "min_abs_margin": round(min(map(abs, margins)), 2),
                       "uncertain_bits": [i for i, m in enumerate(margins)
                                          if abs(m) < min_margin],
                       "margins": margins})
    values = [int(field["value"], 16) for field in fields]
    checks = {"sync_matches": values[3] == 0xa5c39e71,
              "all_cells_separated": all(not f["uncertain_bits"] for f in fields),
              "class_order_valid": class_order_valid and class_count in (1, 2, 3)}
    return {"class": {"number": class_count if checks["class_order_valid"] else None,
                      "name": {1: "undefined", 2: "prefetch", 3: "data_abort"}.get(class_count)
                      if checks["class_order_valid"] else None,
                      "margins": class_margins},
            "fields": dict(zip(("fault_pc", "dfar", "dfsr", "sync"), fields)),
            "checks": checks,
            "accepted": all(checks.values()),
            "accepted_data_abort": all(checks.values()) and class_count == 3}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--corners", nargs=8, type=float, required=True,
                        metavar=("TL_X", "TL_Y", "TR_X", "TR_Y", "BL_X", "BL_Y", "BR_X", "BR_Y"))
    parser.add_argument("--min-margin", type=float, default=15)
    args = parser.parse_args()
    if args.min_margin <= 0:
        parser.error("--min-margin must be positive")
    corners = tuple((args.corners[i], args.corners[i + 1]) for i in (0, 2, 4, 6))
    try:
        from PIL import Image
    except ImportError as exc:
        parser.error(f"Pillow is required to read image files: {exc}")
    with Image.open(args.image) as image:
        result = decode(image.convert("RGB"), corners, args.min_margin)
    print(json.dumps(result, indent=2))
    return 0 if result["accepted"] else 2


if __name__ == "__main__":
    raise SystemExit(main())
