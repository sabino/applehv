#!/usr/bin/env python3
"""Check the pinned NuttX PinePhone LCD Image before a physical test.

This is a build-artifact check. It does not establish that the display works.
"""

import argparse
import gzip
import hashlib
import json
from pathlib import Path
import stat
import struct


MAX_IMAGE = 64 * 1024 * 1024
ENTRY = 0x40080000
FDT_LOAD = 0x4FA00000
TEXT_OFFSET = 0x480000
FLAGS = 0xA


def regular_file(path: Path, minimum: int = 64) -> int:
    info = path.stat()
    if not stat.S_ISREG(info.st_mode) or not minimum <= info.st_size <= MAX_IMAGE:
        raise ValueError(f"expected a regular file of {minimum} bytes to 64 MiB: {path}")
    return info.st_size


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check(raw: Path, compressed: Path, elf: Path) -> dict:
    raw_size = regular_file(raw)
    regular_file(compressed, 1)
    regular_file(elf)
    with raw.open("rb") as stream:
        header = stream.read(64)
    text_offset, image_size, flags = struct.unpack_from("<QQQ", header, 8)
    if header[56:60] != b"ARMd":
        raise ValueError("missing ARM64 Linux Image magic")
    if text_offset != TEXT_OFFSET or flags != FLAGS:
        raise ValueError("unexpected PinePhone LCD Image offset or flags")
    if not raw_size <= image_size <= MAX_IMAGE:
        raise ValueError("Image extent does not cover file within 64 MiB bound")
    if ENTRY + image_size > FDT_LOAD:
        raise ValueError("Image extent overlaps the observed U-Boot FDT load address")

    with elf.open("rb") as stream:
        eh = stream.read(64)
        if eh[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", eh, 18)[0] != 183:
            raise ValueError("expected little-endian AArch64 ELF64")
        entry = struct.unpack_from("<Q", eh, 24)[0]
        phoff = struct.unpack_from("<Q", eh, 32)[0]
        phentsize, phnum = struct.unpack_from("<HH", eh, 54)
        if entry != ENTRY or phentsize < 56 or not 1 <= phnum <= 32:
            raise ValueError("unexpected ELF entry or program-header layout")
        if phoff + phentsize * phnum > elf.stat().st_size:
            raise ValueError("ELF program headers exceed file")
        loads = []
        for index in range(phnum):
            stream.seek(phoff + index * phentsize)
            ph = stream.read(56)
            if struct.unpack_from("<I", ph)[0] == 1:
                loads.append(struct.unpack_from("<QQQQQ", ph, 8))
        if len(loads) != 1:
            raise ValueError("expected one loadable ELF segment")
        file_offset, va, pa, file_size, memory_size = loads[0]
        if (va, pa) != (ENTRY, ENTRY) or file_size > raw_size or memory_size > image_size:
            raise ValueError("ELF load extent differs from Image contract")
        stream.seek(file_offset)
        if stream.read(64) != header:
            raise ValueError("ELF load segment does not begin with the Image header")

    with raw.open("rb") as source, gzip.open(compressed, "rb") as packed:
        while True:
            chunk = source.read(1024 * 1024)
            if packed.read(len(chunk)) != chunk:
                raise ValueError("gzip payload differs from raw Image")
            if not chunk:
                break
        if packed.read(1):
            raise ValueError("gzip payload has trailing bytes")

    return {
        "kind": "pinephone-nuttx-lcd-build-artifact",
        "physical_executed": False,
        "raw_bytes": raw_size,
        "raw_sha256": digest(raw),
        "gzip_sha256": digest(compressed),
        "elf_sha256": digest(elf),
        "entry": hex(entry),
        "load_address": hex(pa),
        "text_offset": hex(text_offset),
        "image_size": hex(image_size),
        "flags": hex(flags),
        "fdt_load_address": hex(FDT_LOAD),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--raw", type=Path, required=True)
    parser.add_argument("--gzip", type=Path, required=True)
    parser.add_argument("--elf", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    report = check(args.raw, args.gzip, args.elf)
    with args.out.open("x") as stream:
        json.dump(report, stream, indent=2)
        stream.write("\n")


if __name__ == "__main__":
    main()
