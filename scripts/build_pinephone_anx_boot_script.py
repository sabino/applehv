#!/usr/bin/env python3
"""Keep ANX7688 inactive in the exact-size PinePhone native U-Boot script."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
from build_pinephone_uboot_bundle import legacy_script


SOURCE_SHA = '438357481c0e3f28cee5f0e340a93c91183b0a944128e9db076d306e1f692ddb'
GPIO_COMMAND = 'gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107 || exit 1\n'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def checked_command(blob):
    if len(blob) != 2470 or sha(blob) != SOURCE_SHA:
        raise ValueError('source is not the pinned native boot script')
    header = bytearray(blob[:64])
    header_crc = struct.unpack_from('>I', header, 4)[0]
    struct.pack_into('>I', header, 4, 0)
    if (zlib.crc32(header) != header_crc or
            zlib.crc32(blob[64:]) != struct.unpack_from('>I', blob, 24)[0]):
        raise ValueError('source U-Boot script CRC mismatch')
    length, reserved = struct.unpack_from('>II', blob, 64)
    if reserved != 0 or length != len(blob) - 72:
        raise ValueError('source U-Boot script length mismatch')
    return blob[72:].decode('ascii')


def build(source, out):
    command = checked_command(source.read_bytes())
    start = 'echo AppleHV XNU boot attempt\n'
    entering = 'echo Entering XNU\n'
    padding = 'echo AppleHV continuing XNU without watchdog       \n'
    if not command.startswith(start) or command.count(entering) != 1 or command.count(padding) != 1:
        raise ValueError('source command layout changed')
    # The four commands gate entry to XNU and run before any native file loads.
    # U-Boot's existing gpio 114 is PD18; the corresponding pins are PD10=106,
    # PD6=102, PD9=105, PD11=107. Keep the output disable first.
    changed = command.replace(start, 'echo AppleHV XNU\n# ANX\n' + GPIO_COMMAND, 1)
    changed = changed.replace(entering, '', 1).replace(padding, '', 1)
    if len(changed) != len(command) or changed.count(GPIO_COMMAND) != 1:
        raise ValueError('new command must preserve the exact 2398-byte body')
    image = legacy_script(changed)
    if len(image) != 2470 or image[72:] != changed.encode('ascii'):
        raise ValueError('new image differs from the exact-size body')
    out = out.resolve()
    if not out.is_relative_to((ROOT / 'work').resolve()) or out.exists():
        raise ValueError('output must be a new directory below work/')
    out.mkdir(parents=True)
    (out / 'native.guarded.cmd').write_text(changed)
    (out / 'native.guarded.scr').write_bytes(image)
    report = {
        'source_sha256': SOURCE_SHA,
        'script_sha256': sha(image),
        'script_bytes': len(image),
        'command_bytes': len(changed),
        'gpio_command': GPIO_COMMAND.strip(),
        'source_changed_only_in_command_body': True,
    }
    (out / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(args.source, args.out), indent=2))


if __name__ == '__main__':
    main()
