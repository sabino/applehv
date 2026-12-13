#!/usr/bin/env python3
"""Stage the visible selector with an exact host rollback.

An eMMC bundle changes only AHVBOOT's router, selector files and exact
Jumpdrive payloads. Historical SD bundles retain their original staging
route. Protected eMMC partitions must be unmounted, and all three live
profile scripts must match the hashes recorded by the selector builder.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import re
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_jumpdrive_native_selector import (
    JUMPDRIVE_SHA256,
    command_from_legacy,
)
from scripts.build_pinephone_visible_selector import (
    FIT_ADDRESS,
    FIT_PATH,
    PROFILES,
    RECORD_ADDRESS,
    RECORDS,
    SCRIPT_ADDRESS,
    TRIAL_RECORD,
    validated_profile_paths,
)
from scripts.build_pinephone_emmc_boot import JUMPDRIVE_PAYLOADS
from applehv.uboot_guard import crc32_guard


HOST_EMMC = Path("/dev/disk/by-id/REPLACE_WITH_VERIFIED_EMMC")
HOST_SD = Path("/dev/disk/by-id/REPLACE_WITH_VERIFIED_SD")


def validate_script_crc(command, entry):
    crc = entry.get("crc32")
    if type(crc) is not int or not 0 <= crc < 2**32:
        raise ValueError("profile CRC32 is missing or invalid")
    stored = int.from_bytes(crc.to_bytes(4, "big"), "little")
    guard = (f'crc32 {SCRIPT_ADDRESS:#x} {entry["bytes"]:#x} 0x4f7fff00 && '
             f'itest.l *0x4f7fff00 == {stored:#x}')
    if guard not in command:
        raise ValueError("router profile checksum guard differs")


def digest(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def checked_copy(source, target, expected):
    source, target = Path(source), Path(target)
    with source.open("rb") as src, target.open("xb") as dst:
        shutil.copyfileobj(src, dst, 1024 * 1024)
        dst.flush()
        os.fsync(dst.fileno())
    if digest(target) != expected:
        raise IOError("copy readback hash mismatch: " + str(target))


def validate_bundle(bundle):
    bundle = Path(bundle)
    report = json.loads((bundle / "report.json").read_text())
    files = {
        "boot.scr": (bundle / "boot.selector.scr", report["router_sha256"]),
        "applehv-selector.itb": (bundle / "applehv-selector.itb",
                                  report["fit_sha256"]),
        "report.json": (bundle / "report.json", digest(bundle / "report.json")),
    }
    if report.get("storage_written") is not False or report.get("physical_executed") is not False:
        raise ValueError("selector bundle has already been marked as executed")
    if report.get("jumpdrive_sha256") != JUMPDRIVE_SHA256:
        raise ValueError("selector does not retain the reviewed Jumpdrive fallback")
    media = report.get("router_storage", "sd")
    if media not in ("sd", "emmc"):
        raise ValueError("invalid selector router storage")
    if media == "emmc":
        expected = {name: {**entry, "path": "/jumpdrive/" + name}
                    for name, entry in JUMPDRIVE_PAYLOADS.items()}
        if (report.get("jumpdrive_payloads") != expected or
                report.get("ahvonce_used") is not False or
                report.get("microsd_modified") is not False or
                report.get("bootloader_written") is not False or
                report.get("profile_crc32_guards") is not True or
                not isinstance(report.get("expected_current_router_sha256"), str) or
                len(report["expected_current_router_sha256"]) != 64):
            raise ValueError("eMMC recovery bundle contract differs")
        files.update({"jumpdrive/" + name:
                      (bundle / "jumpdrive" / name, entry["sha256"])
                      for name, entry in JUMPDRIVE_PAYLOADS.items()})
    expected_profiles = {name for name, _ in PROFILES.values()}
    if set(report.get("profiles", {})) != expected_profiles:
        raise ValueError("selector report must contain all exact profiles")
    paths = validated_profile_paths({code: report["profiles"][name].get("path")
                                    for code, (name, _) in PROFILES.items()})
    if media == "sd" and paths != validated_profile_paths():
        raise ValueError("SD selector profile paths differ")
    for path, expected in files.values():
        if not path.is_file() or path.is_symlink() or digest(path) != expected:
            raise ValueError("selector bundle hash mismatch: " + str(path))
    command = command_from_legacy(files["boot.scr"][0].read_bytes())
    if (FIT_PATH not in command or
            f"bootm 0x{FIT_ADDRESS:x}#selector" not in command):
        raise ValueError("selector router contract differs")
    for code, (name, _) in PROFILES.items():
        expected_path = paths[code]
        profile = report["profiles"][name]
        if (profile.get("path") != expected_path or
                not isinstance(profile.get("bytes"), int) or
                not 0 < profile["bytes"] < 0x10000):
            raise ValueError("selector profile contract differs: " + name)
        required = (
            f"itest.l *0x{RECORD_ADDRESS:x} == 0x{RECORDS[code]:08x}",
            expected_path,
            f'test "${{filesize}}" = "{profile["bytes"]:x}"',
        )
        if any(item not in command for item in required):
            raise ValueError("selector router profile differs: " + name)
        if media == "emmc":
            validate_script_crc(command, profile)
    if (f"0x{RECORDS['F']:08x}" not in command or
            "previous selector failed - recovery" not in command):
        raise ValueError("selector router recovery contract differs")
    if media == "emmc":
        trial = report.get("trial_profile")
        if trial is not None:
            if (not isinstance(trial, dict) or
                    re.fullmatch(r"/profiles/[A-Za-z0-9][A-Za-z0-9._-]*/native\.guarded\.scr", trial.get("path", "")) is None or
                    trial.get("explicit_trial") is not True or
                    trial.get("physical_writes_enabled") is not False or
                    trial.get("rtc_record") != hex(TRIAL_RECORD) or
                    type(trial.get("bytes")) is not int or
                    not 0 < trial["bytes"] < 0x10000 or
                    trial["path"] not in command or
                    f'itest.l *0x{RECORD_ADDRESS:x} == 0x{TRIAL_RECORD:08x}' not in command):
                raise ValueError("RTC trial route contract differs")
            validate_script_crc(command, trial)
        for name, entry in JUMPDRIVE_PAYLOADS.items():
            path = files["jumpdrive/" + name][0]
            if (path.stat().st_size != entry["bytes"] or
                    f'/jumpdrive/{name}' not in command or
                    crc32_guard(entry["address"], path.read_bytes()) not in command):
                raise ValueError("eMMC Jumpdrive load contract differs: " + name)
        if ("AHVONCE" in command or "fatwrite " in command or
                "fatload mmc 0:" in command or
                "setenv devnum 0" in command or
                "setenv distro_bootpart 1" in command):
            raise ValueError("eMMC router still depends on microSD or marker writes")
    return report, files


def validate_live(ahvboot, sd_boot, report):
    ahvboot = Path(ahvboot)
    media = report.get("router_storage", "sd")
    if media == "sd":
        if sd_boot is None:
            raise ValueError("SD selector requires its SD boot mount")
        sd_boot = Path(sd_boot)
        jumpdrive = sd_boot / "boot.jumpdrive.scr"
        if (not jumpdrive.is_file() or jumpdrive.is_symlink() or
                digest(jumpdrive) != JUMPDRIVE_SHA256):
            raise ValueError("microSD reviewed Jumpdrive fallback differs")
    for profile in report["profiles"].values():
        path = ahvboot / profile["path"].lstrip("/")
        if (not path.is_file() or path.is_symlink() or
                not path.resolve().is_relative_to(ahvboot.resolve()) or
                path.stat().st_size != profile["bytes"] or
                digest(path) != profile["sha256"]):
            raise ValueError("live profile differs: " + str(path))
        if media == "emmc" and zlib.crc32(path.read_bytes()) != profile["crc32"]:
            raise ValueError("live profile CRC differs: " + str(path))
    trial = report.get("trial_profile")
    if media == "emmc" and trial is not None:
        path = ahvboot / trial["path"].lstrip("/")
        if (not path.is_file() or path.is_symlink() or
                not path.resolve().is_relative_to(ahvboot.resolve()) or
                path.stat().st_size != trial["bytes"] or digest(path) != trial["sha256"] or
                zlib.crc32(path.read_bytes()) != trial["crc32"]):
            raise ValueError("live RTC trial script differs")
        manifest = path.parent / "manifest.json"
        if (not manifest.is_file() or manifest.is_symlink() or
                digest(manifest) != trial["manifest_sha256"]):
            raise ValueError("live RTC trial manifest differs")
        for entry in trial["files"]:
            filename = entry["name"]
            if Path(filename).name != filename:
                raise ValueError("unsafe RTC trial filename")
            asset = path.parent / filename
            if (not asset.is_file() or asset.is_symlink() or
                    not asset.resolve().is_relative_to(ahvboot.resolve()) or
                    asset.stat().st_size != entry["bytes"] or digest(asset) != entry["sha256"]):
                raise ValueError("live RTC trial dependency differs: " + filename)
    current = (ahvboot if media == "emmc" else sd_boot) / "boot.scr"
    if not current.is_file() or current.is_symlink():
        raise ValueError(media + " boot.scr is not a regular file")
    if (media == "emmc" and
            digest(current) != report["expected_current_router_sha256"]):
        raise ValueError("live eMMC router preimage differs")


def mounted_source(mount):
    mount = Path(mount).resolve(strict=True)
    return Path(subprocess.check_output(
        ["findmnt", "-n", "-o", "SOURCE", "--target", str(mount)],
        text=True).strip()).resolve()


def verify_media(ahvboot, sd_boot=None, router_media="sd"):
    expected_ahvboot = Path(str(HOST_EMMC) + "-part3").resolve(strict=True)
    if mounted_source(ahvboot) != expected_ahvboot:
        raise ValueError("AHVBOOT mount is not Jumpdrive eMMC partition 3")
    if router_media not in ("sd", "emmc"):
        raise ValueError("invalid selector router storage")
    if router_media == "sd" or sd_boot is not None:
        if sd_boot is None:
            raise ValueError("SD selector requires its SD boot mount")
        expected_sd = Path(str(HOST_SD) + "-part1").resolve(strict=True)
        if mounted_source(sd_boot) != expected_sd:
            raise ValueError("SD boot mount is not Jumpdrive microSD partition 1")
    for number in (1, 2, 4, 5):
        link = Path(str(HOST_EMMC) + f"-part{number}")
        if number in (4, 5) and not link.exists():
            continue
        partition = link.resolve(strict=True)
        result = subprocess.run(
            ["findmnt", "-n", "-o", "TARGET", "--source", str(partition)],
            capture_output=True, text=True, check=False)
        if result.stdout.strip():
            raise ValueError(f"protected eMMC partition {number} is mounted")


def managed_targets(ahvboot, sd_boot, media):
    ahvboot = Path(ahvboot)
    if media not in ("sd", "emmc") or (media == "sd" and sd_boot is None):
        raise ValueError("invalid router storage or missing SD mount")
    targets = {
        "boot.scr": (ahvboot if media == "emmc" else Path(sd_boot)) / "boot.scr",
        "applehv-selector.itb": ahvboot / "selector/applehv-selector.itb",
        "report.json": ahvboot / "selector/report.json",
    }
    if media == "emmc":
        targets.update({"jumpdrive/" + name: ahvboot / "jumpdrive" / name
                        for name in JUMPDRIVE_PAYLOADS})
    return targets


def rollback_manifest(backup):
    path = Path(backup) / "rollback.json"
    if not path.is_file() or path.is_symlink():
        raise ValueError("rollback manifest is not a regular file")
    report = json.loads(path.read_text())
    if report.get("router_storage") not in ("sd", "emmc"):
        raise ValueError("invalid rollback router storage")
    return report


def restore_files(ahvboot, sd_boot, backup, *, dry_run=False):
    """Restore only verified staged files; deactivate the candidate router first."""
    backup = Path(backup)
    report = rollback_manifest(backup)
    media = report["router_storage"]
    targets = managed_targets(ahvboot, sd_boot, media)
    if (set(report.get("before", {})) != set(targets) or
            set(report.get("after", {})) != set(targets)):
        raise ValueError("rollback filename set differs from managed boot files")
    for name, target in targets.items():
        root = Path(sd_boot if name == "boot.scr" and media == "sd" else ahvboot).resolve()
        if (target.is_symlink() or not target.resolve().is_relative_to(root) or
                not target.is_file() or digest(target) != report["after"][name]):
            raise ValueError("rollback live file differs: " + name)
        temporary = target.with_name(target.name + ".applehv-restore")
        if temporary.exists() or temporary.is_symlink():
            raise FileExistsError(temporary)
        previous = report["before"][name]
        if previous is not None:
            source = backup / name
            if (source.is_symlink() or not source.is_file() or
                    not source.resolve().is_relative_to(backup.resolve()) or
                    digest(source) != previous):
                raise ValueError("rollback backup differs: " + name)
    restored, removed = [], []
    planned = list(targets)
    if not dry_run:
        # targets inserts boot.scr first. Once it is restored, a reset cannot
        # select this candidate while its remaining files are being removed.
        try:
            for name, target in targets.items():
                previous = report["before"][name]
                if previous is None:
                    target.unlink()
                    removed.append(name)
                elif previous != report["after"][name]:
                    temporary = target.with_name(target.name + ".applehv-restore")
                    checked_copy(backup / name, temporary, previous)
                    os.replace(temporary, target)
                    restored.append(name)
                if previous is None:
                    if target.exists():
                        raise IOError("rollback removal readback failed: " + name)
                elif digest(target) != previous:
                    raise IOError("rollback readback failed: " + name)
                if name == "boot.scr":
                    # Persist deactivation before removing recovery payloads.
                    os.sync()
        finally:
            os.sync()
    return {"passed": True, "dry_run": dry_run, "router_storage": media,
            "planned_files": planned, "restored": restored, "removed": removed,
            "backup_preserved": True}


def stage_files(bundle, ahvboot, sd_boot, backup, *, dry_run=False):
    bundle, ahvboot = Path(bundle), Path(ahvboot)
    sd_boot = None if sd_boot is None else Path(sd_boot)
    backup = Path(backup)
    report, files = validate_bundle(bundle)
    media = report.get("router_storage", "sd")
    validate_live(ahvboot, sd_boot, report)
    if backup.exists():
        raise FileExistsError(backup)
    selector = ahvboot / "selector"
    directories = [selector] + ([ahvboot / "jumpdrive"] if media == "emmc" else [])
    for directory in directories:
        if directory.is_symlink() or (directory.exists() and not directory.is_dir()):
            raise ValueError("unsafe live boot directory: " + str(directory))
    ahvboot_needed = sum(path.stat().st_size for name, (path, _) in files.items()
                         if media == "emmc" or name != "boot.scr")
    if shutil.disk_usage(ahvboot).free < ahvboot_needed + 1024 * 1024:
        raise ValueError("AHVBOOT lacks staging and rollback space")
    if media == "sd":
        sd_needed = files["boot.scr"][0].stat().st_size + 1024 * 1024
        if shutil.disk_usage(sd_boot).free < sd_needed:
            raise ValueError("SD boot partition lacks router staging space")

    targets = managed_targets(ahvboot, sd_boot, media)
    prior = {}
    for name, target in targets.items():
        if target.with_name(target.name + ".applehv-new").exists():
            raise FileExistsError(target.with_name(target.name + ".applehv-new"))
        if target.with_name(target.name + ".applehv-restore").exists():
            raise FileExistsError(target.with_name(target.name + ".applehv-restore"))
        if target.exists():
            if not target.is_file() or target.is_symlink():
                raise ValueError("unsafe existing selector target: " + str(target))
            prior[name] = digest(target)
        else:
            prior[name] = None
    writes = (["AHVBOOT:/" + name for name in targets
               if name.startswith("jumpdrive/")] if media == "emmc" else [])
    writes += ["AHVBOOT:/selector/applehv-selector.itb",
               "AHVBOOT:/selector/report.json",
               ("AHVBOOT" if media == "emmc" else "microSD") + ":/boot.scr"]
    result = {
        "passed": True, "dry_run": dry_run, "router_storage": media,
        "writes": [] if dry_run else writes, "planned_writes": writes,
        "protected_partitions_mounted": False, "backup": str(backup.resolve()),
        "before": prior,
        "after": {name: expected for name, (_, expected) in files.items()},
        "profile_hashes_verified": {
            name: item["sha256"] for name, item in report["profiles"].items()
        },
    }
    if dry_run:
        return result

    backup.mkdir(parents=True)
    for name, target in targets.items():
        if prior[name] is not None:
            (backup / name).parent.mkdir(parents=True, exist_ok=True)
            checked_copy(target, backup / name, prior[name])
    if media == "sd":
        checked_copy(sd_boot / "boot.jumpdrive.scr", backup / "boot.jumpdrive.scr",
                     JUMPDRIVE_SHA256)
    (backup / "rollback.json").write_text(json.dumps({
        "router_storage": media, "before": prior, "after": result["after"],
    }, indent=2) + "\n")

    created_directories = []
    for directory in directories:
        if not directory.exists():
            created_directories.append(directory)
        directory.mkdir(exist_ok=True)
    installed = []
    temporaries = []
    try:
        order = [name for name in files if name.startswith("jumpdrive/")]
        order += ["applehv-selector.itb", "report.json", "boot.scr"]
        for name in order:
            source, expected = files[name]
            target = targets[name]
            temporary = target.with_name(target.name + ".applehv-new")
            if temporary.exists():
                raise FileExistsError(temporary)
            temporaries.append(temporary)
            checked_copy(source, temporary, expected)
            os.replace(temporary, target)
            installed.append(name)
            if digest(target) != expected:
                raise IOError("staged selector hash mismatch: " + name)
        os.sync()
    except BaseException:
        for name in reversed(installed):
            target = targets[name]
            temporary = target.with_name(target.name + ".applehv-restore")
            if prior[name] is None:
                target.unlink(missing_ok=True)
            else:
                checked_copy(backup / name, temporary, prior[name])
                os.replace(temporary, target)
        for temporary in temporaries:
            temporary.unlink(missing_ok=True)
        for directory in reversed(created_directories):
            directory.rmdir()
        os.sync()
        raise
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    operation = parser.add_mutually_exclusive_group(required=True)
    operation.add_argument("--bundle", type=Path)
    operation.add_argument("--restore", action="store_true",
                           help="restore the exact host backup after verifying live hashes")
    parser.add_argument("--ahvboot-mount", type=Path, required=True)
    parser.add_argument("--sd-mount", type=Path,
                        help="required only for historical SD-router bundles")
    parser.add_argument("--backup", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    if args.out.exists():
        raise FileExistsError(args.out)
    report = rollback_manifest(args.backup) if args.restore else validate_bundle(args.bundle)[0]
    verify_media(args.ahvboot_mount, args.sd_mount,
                 report.get("router_storage", "sd"))
    if args.restore:
        result = restore_files(args.ahvboot_mount, args.sd_mount, args.backup,
                               dry_run=args.dry_run)
    else:
        result = stage_files(args.bundle, args.ahvboot_mount, args.sd_mount,
                             args.backup, dry_run=args.dry_run)
    with args.out.open("x") as stream:
        json.dump(result, stream, indent=2)
        stream.write("\n")
        stream.flush()
        os.fsync(stream.fileno())
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
