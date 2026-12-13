#!/usr/bin/env python3
"""Decode a bounded RGB332 thumbnail captured from the PinePhone scanout."""

import argparse
from pathlib import Path
import re

WIDTH = 80
HEIGHT = 120
ROW = re.compile(r"AHVTH([0-9]+):([0-9a-f]{160})")


def decode(raw):
    text = raw.decode("latin1").replace("\r", "")
    begin = "AppleHV thumbnail begin frame=4 width=80 height=120 rgb332"
    end = "AppleHV thumbnail end frame=4"
    if text.count(begin) != 1 or text.count(end) != 1:
        raise ValueError("expected one complete frame-4 capture")
    body = text.split(begin, 1)[1].split(end, 1)[0]
    rows = []
    for line in body.splitlines():
        if not line.startswith("AHVTH"):
            continue
        match = ROW.fullmatch(line)
        if match is None or int(match.group(1)) != len(rows):
            raise ValueError("thumbnail row missing, repeated, or malformed")
        rows.append(bytes.fromhex(match.group(2)))
    if len(rows) != HEIGHT:
        raise ValueError(f"expected {HEIGHT} rows; got {len(rows)}")
    pixels = bytearray()
    for row in rows:
        if len(row) != WIDTH:
            raise ValueError("thumbnail row width mismatch")
        for value in row:
            pixels.extend((((value >> 5) & 7) * 255 // 7,
                           ((value >> 2) & 7) * 255 // 7,
                           (value & 3) * 85))
    return f"P6\n{WIDTH} {HEIGHT}\n255\n".encode() + pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("uart", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error("output already exists")
    image = decode(args.uart.read_bytes())
    args.output.write_bytes(image)
    print(f"wrote {args.output} ({WIDTH}x{HEIGHT})")


if __name__ == "__main__":
    main()
