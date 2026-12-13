#!/usr/bin/env python3
"""Disable the 7E18 delayed BSD reboot in a checked private parent."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys


ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path, required=True)
parser.add_argument('--out', type=Path, required=True)
parser.add_argument('--source-manifest-sha256', default=
                    '6788fb4e58cfc8548ce9ab9aabd1fe0782be17f2f6906b103453e4fe82e98940')
args = parser.parse_args()
SOURCE, OUTPUT = args.source.resolve(), args.out.resolve()
work_root = (ROOT / 'work').resolve()
if not SOURCE.is_relative_to(work_root) or not OUTPUT.is_relative_to(work_root):
    parser.error('source and output must be beneath ignored work/')
SOURCE_STORAGE_SHA256 = "d5be988d4d0f79c4603c63762c4921d3e33d3c5ca85961f4195046ebb8dfbb2e"
CALLSITE = 0xC0810012
STORAGE_BASE = 0xC0810000
TIMED_REBOOT_TARGET = 0xC0808001
STORAGE_BOOTSTRAP_TARGET = 0xC0812B85

sys.path.insert(0, str(ROOT / "scripts"))
from build_pinephone_xnu_timed_reboot import thumb_bl  # noqa: E402


def digest(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def require(value, message):
    if not value:
        raise RuntimeError(message)


def decode_thumb_bl(site, encoded):
    require(len(encoded) == 4, "Thumb BL must be four bytes")
    first = int.from_bytes(encoded[:2], "little")
    second = int.from_bytes(encoded[2:], "little")
    require(first & 0xF800 == 0xF000 and second & 0xD000 == 0xD000,
            "not a Thumb BL encoding")
    sign = (first >> 10) & 1
    j1 = (second >> 13) & 1
    j2 = (second >> 11) & 1
    i1 = 1 ^ j1 ^ sign
    i2 = 1 ^ j2 ^ sign
    bits = (sign << 24) | (i1 << 23) | (i2 << 22) | \
           ((first & 0x3FF) << 12) | ((second & 0x7FF) << 1)
    if sign:
        bits -= 1 << 25
    return (site + 4 + bits) | 1


def main():
    require(not OUTPUT.exists(), f"output already exists: {OUTPUT}")
    require(digest(SOURCE / "manifest.json") == args.source_manifest_sha256,
            "source manifest changed")
    source_manifest = json.loads((SOURCE / 'manifest.json').read_text())
    for item in source_manifest['files']:
        require(digest(SOURCE / item['name']) == item['sha256'],
                'source file hash differs: ' + item['name'])
    require(digest(SOURCE / "storage.bin") == SOURCE_STORAGE_SHA256,
            "source storage changed")
    shutil.copytree(SOURCE, OUTPUT)

    storage_path = OUTPUT / "storage.bin"
    storage = bytearray(storage_path.read_bytes())
    offset = CALLSITE - STORAGE_BASE
    old = thumb_bl(CALLSITE, TIMED_REBOOT_TARGET)
    new = thumb_bl(CALLSITE, STORAGE_BOOTSTRAP_TARGET)
    require(storage[offset:offset + 4] == old,
            "timed-reboot storage wrapper callsite differs")
    require(decode_thumb_bl(CALLSITE, old) == TIMED_REBOOT_TARGET,
            "old Thumb BL target decode failed")
    require(decode_thumb_bl(CALLSITE, new) == STORAGE_BOOTSTRAP_TARGET,
            "new Thumb BL target decode failed")
    storage[offset:offset + 4] = new
    storage_path.write_bytes(storage)

    manifest_path = OUTPUT / "manifest.json"
    manifest = json.loads(manifest_path.read_text())
    manifest["profile"] = "iphone313-stage4-runtime-activation-longrun-no-bsd-timer"
    manifest["delayed_bsd_reboot_seconds"] = None
    manifest["timed_bsd_reboot_disabled"] = True
    manifest["timed_bsd_reboot_disable"] = {
        "storage_callsite": hex(CALLSITE),
        "before_target": hex(TIMED_REBOOT_TARGET),
        "after_target": hex(STORAGE_BOOTSTRAP_TARGET),
        "effect": "call the same private storage bootstrap directly without scheduling the delayed BSD reboot",
    }
    manifest["recovery_limit"] = (
        "No timed A64 watchdog or delayed BSD reboot is active. The profile "
        "runs until an explicit shutdown, reset, or power cycle; the selector "
        "one-shot recovery record remains armed for the next reset."
    )
    manifest["physical_executed"] = False
    item = next(entry for entry in manifest["files"] if entry["name"] == "storage.bin")
    item["bytes"] = storage_path.stat().st_size
    item["sha256"] = digest(storage_path)
    item["source"] = str(Path(__file__).resolve())
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")

    changed_offsets = [index for index, (a, b) in enumerate(zip(
        (SOURCE / "storage.bin").read_bytes(), storage)) if a != b]
    require(changed_offsets and all(offset <= index < offset + 4 for index in changed_offsets),
            "storage changes escaped the exact callsite")
    changed_files = []
    unchanged_files = []
    for path in sorted(OUTPUT.iterdir()):
        record = {"name": path.name, "bytes": path.stat().st_size,
                  "sha256": digest(path)}
        if digest(SOURCE / path.name) == record["sha256"]:
            unchanged_files.append(record)
        else:
            changed_files.append(record)
    require([item["name"] for item in changed_files] == ["manifest.json", "storage.bin"],
            "unexpected profile2 file changes")
    report = {
        "passed": True,
        "source_manifest_sha256": digest(SOURCE / 'manifest.json'),
        "source_storage_sha256": SOURCE_STORAGE_SHA256,
        "callsite": hex(CALLSITE),
        "callsite_before": old.hex(),
        "callsite_after": new.hex(),
        "before_target": hex(decode_thumb_bl(CALLSITE, old)),
        "after_target": hex(decode_thumb_bl(CALLSITE, new)),
        "changed_storage_offsets": changed_offsets,
        "timed_bsd_reboot_disabled": True,
        "watchdog_arming_absent": True,
        "changed_files": changed_files,
        "unchanged_files": unchanged_files,
    }
    (OUTPUT / "build-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
