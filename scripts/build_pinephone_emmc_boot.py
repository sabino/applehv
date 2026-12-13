#!/usr/bin/env python3
"""Prepare an eMMC-only RTC router using the accepted selector and Jumpdrive.

Only new regular files are created. No bootloader, environment, partition or
device is written. The existing SD route is neither read as a live mount nor
modified by this builder.
"""

import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.uboot_guard import crc32_guard, guarded_boot
from scripts.build_jumpdrive_native_selector import (
    JUMPDRIVE_SHA256, command_from_legacy,
)
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_pinephone_visible_selector import (
    PROFILES, TRIAL_RECORD, router_command, validated_profile_paths,
)


# Preserved known-good PinePhone 1.2 Jumpdrive inputs, not Apple assets.
JUMPDRIVE_PAYLOADS = {
    "Image.gz": {
        "bytes": 8914341,
        "sha256": "5edfd8b7e7e489c1a474c4fa798cc90135d6d191871b9a4868c2831644a4a89f",
        "address": 0x44080000,
        "uncompressed_bytes": 19261448,
    },
    "initramfs.gz": {
        "bytes": 1073833,
        "sha256": "ba23894a9528c62afd0c137d74aca9a452ded603ac98ef802ee5e32c63336aa1",
        "address": 0x4FE00000,
        "uncompressed_bytes": 1886720,
    },
    "sun50i-a64-pinephone-1.2.dtb": {
        "bytes": 35950,
        "sha256": "01f56904c6435ac9e55915bf333161372fcba73f8ef2dd91aaa2c820202737e6",
        "address": 0x4FA00000,
    },
}


def digest(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def checked_input(path, expected=None):
    path = Path(path)
    if not path.is_file() or path.is_symlink():
        raise ValueError("input must be a regular non-symlink file: " + str(path))
    data = path.read_bytes()
    if expected is not None and (
            len(data) != expected["bytes"] or
            hashlib.sha256(data).hexdigest() != expected["sha256"]):
        raise ValueError("input hash/size differs: " + str(path))
    return data


def recovery_command(payloads):
    if set(payloads) != set(JUMPDRIVE_PAYLOADS):
        raise ValueError("all exact Jumpdrive payloads are required")
    commands = [
        "setenv bootargs loglevel=0 silent console=tty0 vt.global_cursor_default=0",
        "gpio set 114",
    ]
    # The kernel remains compressed on FAT. Explicit addresses avoid reliance
    # on a saved environment; loading or validating any asset must succeed.
    for name in ("Image.gz", "sun50i-a64-pinephone-1.2.dtb", "initramfs.gz"):
        expected = JUMPDRIVE_PAYLOADS[name]
        data = payloads[name]
        if len(data) != expected["bytes"]:
            raise ValueError("Jumpdrive payload size differs: " + name)
        address = expected["address"]
        commands += [
            f"fatload mmc 1:3 {address:#x} /jumpdrive/{name}",
            f'test "${{filesize}}" = "{len(data):x}"',
            crc32_guard(address, data),
        ]
        if name == "Image.gz":
            commands += [
                "unzip 0x44080000 0x40080000",
                f'test "${{filesize}}" = "{expected["uncompressed_bytes"]:x}"',
            ]
    return guarded_boot(commands, (
        "booti 0x40080000 "
        f'0x4fe00000:{JUMPDRIVE_PAYLOADS["initramfs.gz"]["bytes"]:#x} '
        "0x4fa00000"))


def build(selector_bundle, jumpdrive_directory, profile_scripts, current_router,
          output, trial_directory=None, profile_paths=None):
    output = Path(output)
    if output.exists():
        raise FileExistsError(output)
    selector_bundle, jumpdrive_directory = map(
        Path, (selector_bundle, jumpdrive_directory))
    report_bytes = checked_input(selector_bundle / "report.json")
    old = json.loads(report_bytes)
    if (old.get("storage_written") is not False or
            old.get("physical_executed") is not False or
            old.get("jumpdrive_sha256") != JUMPDRIVE_SHA256):
        raise ValueError("selector input is not the retained reviewed bundle")
    fit = checked_input(selector_bundle / "applehv-selector.itb", {
        "bytes": old["fit_bytes"], "sha256": old["fit_sha256"],
    })
    original_jumpdrive = checked_input(jumpdrive_directory / "boot.scr")
    if hashlib.sha256(original_jumpdrive).hexdigest() != JUMPDRIVE_SHA256:
        raise ValueError("Jumpdrive script differs from reviewed original")
    command_from_legacy(original_jumpdrive)
    payloads = {}
    for name, expected in JUMPDRIVE_PAYLOADS.items():
        data = checked_input(jumpdrive_directory / name, expected)
        if name.endswith(".gz"):
            if len(gzip.decompress(data)) != expected["uncompressed_bytes"]:
                raise ValueError("Jumpdrive decompression size differs: " + name)
        payloads[name] = data
    if set(profile_scripts) != set(PROFILES):
        raise ValueError("all profile scripts are required")
    paths = validated_profile_paths(profile_paths)
    previous_router = checked_input(current_router)
    command_from_legacy(previous_router)
    profiles = {}
    for code, path in profile_scripts.items():
        profiles[code] = checked_input(path)
        command_from_legacy(profiles[code])
    trial, trial_metadata = None, None
    if trial_directory is not None:
        trial_directory = Path(trial_directory)
        if re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", trial_directory.name) is None:
            raise ValueError("unsafe trial profile directory")
        manifest_bytes = checked_input(trial_directory / "manifest.json")
        manifest = json.loads(manifest_bytes)
        if (manifest.get("explicit_trial") is not True or
                manifest.get("physical_writes_enabled") is not False):
            raise ValueError("RTC trial must be an explicit volatile candidate")
        for entry in manifest["files"]:
            if Path(entry["name"]).name != entry["name"]:
                raise ValueError("unsafe trial filename")
            checked_input(trial_directory / entry["name"], entry)
        data = checked_input(trial_directory / "native.guarded.scr")
        command_from_legacy(data)
        path = "/profiles/" + trial_directory.name + "/native.guarded.scr"
        trial = (path, data)
        trial_metadata = {
            "path": path, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
            "crc32": zlib.crc32(data), "rtc_record": hex(TRIAL_RECORD),
            "manifest_sha256": hashlib.sha256(manifest_bytes).hexdigest(),
            "files": manifest["files"], "explicit_trial": True,
            "physical_writes_enabled": False,
        }
    command = router_command(
        recovery_command(payloads), len(fit),
        {code: len(data) for code, data in profiles.items()},
        recovery_media="emmc", profile_payloads=profiles, trial_profile=trial,
        profile_paths=paths)
    router = legacy_script(command)
    result = {
        **old,
        "schema_version": 2,
        "router_storage": "emmc",
        "router_path": "/boot.scr",
        "router_bytes": len(router),
        "router_sha256": hashlib.sha256(router).hexdigest(),
        "expected_current_router_sha256": hashlib.sha256(previous_router).hexdigest(),
        "source_selector_report_sha256": hashlib.sha256(report_bytes).hexdigest(),
        "selector_fit_reused_byte_identical": True,
        "jumpdrive_payloads": {
            name: {**entry, "path": "/jumpdrive/" + name}
            for name, entry in JUMPDRIVE_PAYLOADS.items()
        },
        "profiles": {
            PROFILES[code][0]: {
                "path": paths[code], "bytes": len(data),
                "sha256": hashlib.sha256(data).hexdigest(),
                "crc32": zlib.crc32(data),
            } for code, data in profiles.items()
        },
        "profile_crc32_guards": True,
        "trial_profile": trial_metadata,
        "ahvonce_used": False,
        "microsd_modified": False,
        "bootloader_written": False,
        "storage_written": False,
        "physical_executed": False,
    }
    output.mkdir(parents=True)
    (output / "jumpdrive").mkdir()
    for name, data in payloads.items():
        (output / "jumpdrive" / name).write_bytes(data)
    (output / "applehv-selector.itb").write_bytes(fit)
    (output / "boot.selector.cmd").write_text(command, encoding="ascii")
    (output / "boot.selector.scr").write_bytes(router)
    (output / "report.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--selector-bundle", type=Path, required=True)
    parser.add_argument("--jumpdrive-directory", type=Path, required=True)
    parser.add_argument("--iphone313-script", type=Path, required=True)
    parser.add_argument("--m68-script", type=Path, required=True)
    parser.add_argument("--n45-script", type=Path, required=True)
    parser.add_argument("--current-router", type=Path, required=True,
                        help="verified current AHVBOOT boot.scr work copy")
    for code, label in (("3", "iphone313"), ("M", "m68"), ("N", "n45")):
        parser.add_argument("--" + label + "-directory", default=str(Path(PROFILES[code][1]).parent).lstrip("/"),
                            help="existing verified AHVBOOT profile directory; preserves older profiles")
    parser.add_argument("--trial-directory", type=Path,
                        help="verified existing AHVBOOT explicit COW/stall profile")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(build(
        args.selector_bundle, args.jumpdrive_directory,
        {"3": args.iphone313_script, "M": args.m68_script, "N": args.n45_script},
        args.current_router, args.out, args.trial_directory,
        {code: "/" + getattr(args, label + "_directory") + "/native.guarded.scr"
         for code, label in (("3", "iphone313"), ("M", "m68"), ("N", "n45"))}), indent=2))


if __name__ == "__main__":
    main()
