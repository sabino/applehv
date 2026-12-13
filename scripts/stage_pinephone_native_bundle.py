#!/usr/bin/env python3
"""Stage hash-pinned AHVBOOT files with a rollback and Jumpdrive USB preflight.

The manifest names local candidate files and exact current/candidate SHA-256
hashes. Files default to AHVBOOT/native; an explicit profile_directory may
select AHVBOOT/profiles/<slug>. It never formats a volume or writes to a raw
block device.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess

if __package__:
    from scripts.pinephone_jumpdrive_uart import (HOST_EMMC,
                                                  ensure_usb_peripheral,
                                                  run as uart_run)
else:
    from pinephone_jumpdrive_uart import (HOST_EMMC, ensure_usb_peripheral,
                                         run as uart_run)

ALLOWED = {"kernel.bin", "display.bin", "console.bin", "timer.bin",
           "audio.bin", "storage.bin", "input.bin", "device-tree.bin",
           "native.guarded.scr", "initializer.bin"}
PROFILE_ALLOWED = ALLOWED | {"policy.bin", "module.bin", "manifest.json"}


def digest(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for chunk in iter(lambda: stream.read(4 * 1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def checked_copy(source, target, expected):
    with Path(source).open("rb") as src, Path(target).open("xb") as dst:
        shutil.copyfileobj(src, dst, 1024 * 1024)
        dst.flush()
        os.fsync(dst.fileno())
    if digest(target) != expected:
        raise IOError("copy readback hash mismatch: " + str(target))


def profile_directory(manifest, boot_mount):
    name = manifest.get("profile_directory", "native")
    if not isinstance(name, str) or (name != "native" and
            re.fullmatch(r"profiles/[A-Za-z0-9][A-Za-z0-9._-]*", name) is None):
        raise ValueError("unsafe profile directory")
    root = Path(boot_mount)
    target = root
    for part in name.split("/"):
        target = target / part
        if target.is_symlink():
            raise ValueError("profile directory must not contain symlinks")
    if not target.resolve().is_relative_to(root.resolve()):
        raise ValueError("profile directory escapes AHVBOOT")
    return target


def validate(manifest, boot_mount):
    native = profile_directory(manifest, boot_mount)
    allowed = (ALLOWED if manifest.get("profile_directory", "native") == "native"
               else PROFILE_ALLOWED)
    entries = manifest["files"]
    if not entries or not isinstance(entries, list):
        raise ValueError("manifest must list boot files")
    rollback_name = manifest["rollback_name"]
    if not rollback_name.startswith("rollback-") or "/" in rollback_name or \
            rollback_name in (".", ".."):
        raise ValueError("unsafe rollback name")
    seen = set()
    for entry in entries:
        name = entry["name"]
        if name not in allowed or name in seen:
            raise ValueError("unsafe or duplicate boot filename")
        seen.add(name)
        source = Path(entry["candidate_path"])
        if not source.is_file() or source.is_symlink() or \
                digest(source) != entry["candidate_sha256"]:
            raise ValueError("candidate hash mismatch: " + name)
        live = native / name
        if not live.is_file() or live.is_symlink() or \
                digest(live) != entry["expected_current_sha256"]:
            raise ValueError("live boot file hash mismatch: " + name)
    checks = manifest.get("kernel_word_checks", [])
    if "display.bin" in seen and "kernel.bin" in seen and not checks:
        raise ValueError("display and kernel staging require kernel word checks")
    if checks:
        kernel_entry = next((e for e in entries if e["name"] == "kernel.bin"),
                            None)
        if kernel_entry is None:
            raise ValueError("kernel word checks require a staged kernel")
        kernel = Path(kernel_entry["candidate_path"]).read_bytes()
        for check in checks:
            offset = int(check["offset"], 0)
            expected = int(check["value"], 0)
            if offset < 0 or offset + 4 > len(kernel) or \
                    struct.unpack_from("<I", kernel, offset)[0] != expected:
                raise ValueError("kernel callback mismatch at " +
                                 check["offset"])
    initializer_checks = manifest.get("initializer_word_checks", [])
    if "initializer.bin" in seen and not initializer_checks:
        raise ValueError("initializer staging requires vector word checks")
    if initializer_checks:
        initializer_entry = next((e for e in entries
                                  if e["name"] == "initializer.bin"), None)
        if initializer_entry is None:
            raise ValueError("initializer word checks require a staged initializer")
        initializer = Path(initializer_entry["candidate_path"]).read_bytes()
        for check in initializer_checks:
            offset = int(check["offset"], 0)
            expected = int(check["value"], 0)
            if offset < 0 or offset + 4 > len(initializer) or \
                    struct.unpack_from("<I", initializer, offset)[0] != expected:
                raise ValueError("initializer vector mismatch at " +
                                 check["offset"])
    rollback = native / rollback_name
    if rollback.exists():
        raise FileExistsError(rollback)
    return native, rollback, entries


def stage_files(manifest, boot_mount):
    native, rollback, entries = validate(manifest, boot_mount)
    needed = sum((native / e["name"]).stat().st_size +
                 Path(e["candidate_path"]).stat().st_size for e in entries)
    if shutil.disk_usage(native).free < needed + 1024 * 1024:
        raise ValueError("AHVBOOT lacks space for candidate and exact rollback")
    rollback.mkdir(exist_ok=False)
    changed = []
    try:
        for entry in entries:
            name = entry["name"]
            checked_copy(native / name, rollback / name,
                         entry["expected_current_sha256"])
        for entry in entries:
            name = entry["name"]
            temporary = native / (name + ".applehv-new")
            if temporary.exists():
                raise FileExistsError(temporary)
            checked_copy(entry["candidate_path"], temporary,
                         entry["candidate_sha256"])
            os.replace(temporary, native / name)
            changed.append(name)
            if digest(native / name) != entry["candidate_sha256"]:
                raise IOError("staged boot file hash mismatch: " + name)
        os.sync()
        return {"rollback": str(rollback),
                "files": {e["name"]: {"before": e["expected_current_sha256"],
                                       "after": e["candidate_sha256"]}
                          for e in entries}}
    except Exception:
        for name in changed:
            old = next(e["expected_current_sha256"] for e in entries
                       if e["name"] == name)
            temporary = native / (name + ".applehv-restore")
            checked_copy(rollback / name, temporary, old)
            os.replace(temporary, native / name)
            if digest(native / name) != old:
                raise IOError("rollback hash mismatch: " + name)
        os.sync()
        raise


def verify_host_media(boot_mount, manifest):
    boot_mount = Path(boot_mount)
    source = subprocess.check_output(
        ["findmnt", "-n", "-o", "SOURCE", "--target", str(boot_mount)],
        text=True).strip()
    expected = Path(str(HOST_EMMC) + "-part3").resolve()
    if Path(source).resolve() != expected:
        raise ValueError("AHVBOOT mount is not the Jumpdrive eMMC partition 3")
    for number in (1, 2, 4, 5):
        link = Path(str(HOST_EMMC) + f"-part{number}")
        # The reserved OS windows are exposed only by the enlarged GPT.
        if number in (4, 5) and not link.exists():
            continue
        partition = link.resolve()
        mounted = subprocess.run(
            ["findmnt", "-n", "-o", "TARGET", "--source", str(partition)],
            capture_output=True, text=True, check=False)
        if mounted.stdout.strip():
            raise ValueError(f"eMMC partition {number} is host-mounted; unmount it before staging")
    # Jumpdrive's UART shell owns readable eMMC nodes even when the laptop's
    # raw USB block devices are not accessible to the regular user.
    output = uart_run("sha256sum /dev/mmcblk2p1 /dev/mmcblk2p2", 120)
    if f'{manifest["root_sha256"]}  /dev/mmcblk2p1' not in output:
        raise ValueError("root partition hash mismatch")
    if f'{manifest["data_sha256"]}  /dev/mmcblk2p2' not in output:
        raise ValueError("data partition hash mismatch")


def stage(manifest, boot_mount, *, usb_preflight=ensure_usb_peripheral,
          media_check=verify_host_media):
    # This call repairs `not attached` before any host mount or file check.
    usb = usb_preflight()
    media_check(boot_mount, manifest)
    result = stage_files(manifest, boot_mount)
    result["usb"] = usb
    return result


def verify_archive_media(boot_mount):
    """Ensure that only the host owns AHVBOOT while archiving old rollbacks."""
    source = subprocess.check_output(
        ["findmnt", "-n", "-o", "SOURCE", "--target", str(boot_mount)],
        text=True).strip()
    if Path(source).resolve() != Path(str(HOST_EMMC) + "-part3").resolve():
        raise ValueError("AHVBOOT mount is not the Jumpdrive eMMC partition 3")
    for number in (1, 2, 4, 5):
        link = Path(str(HOST_EMMC) + f"-part{number}")
        if number in (4, 5) and not link.exists():
            continue
        partition = link.resolve()
        mounted = subprocess.run(
            ["findmnt", "-n", "-o", "TARGET", "--source", str(partition)],
            capture_output=True, text=True, check=False)
        if mounted.stdout.strip():
            raise ValueError(f"eMMC partition {number} is host-mounted")


def archive_volume_sources(manifest):
    """Name actual inspected volumes; never mislabel isolated data as N45 p2.

    Legacy defaults are unchanged. The one reviewed logical 7E18 window has
    fixed bounds; this option cannot accept arbitrary raw-device ranges.
    """
    layout = manifest.get("archive_volume_layout")
    if layout is None:
        return "/dev/mmcblk2p1", "/dev/mmcblk2p2"
    if layout == "7E18-isolated-1g" and manifest.get("profile_directory") == "profiles/iphone313":
        return "/dev/mmcblk2@6293504+846240", "/dev/mmcblk2@7141376+1048576"
    if layout == "4A102-M68AP-isolated-1g" and manifest.get("profile_directory") == "profiles/m68ap":
        return "/dev/mmcblk2@4196352+545968", "/dev/mmcblk2@4743168+1048576"
    raise ValueError("unreviewed archive volume layout")


def archive_rollback_location(manifest, native):
    """Only the observed M68 sibling layout may archive outside the profile."""
    layout = manifest.get("archive_rollback_layout")
    if layout is None:
        return native, lambda name: name.startswith("rollback-") and "/" not in name
    if (layout != "m68ap-siblings-20261001" or
            manifest.get("profile_directory") != "profiles/m68ap" or
            manifest.get("archive_volume_layout") != "4A102-M68AP-isolated-1g"):
        raise ValueError("unreviewed rollback archive layout")
    pattern = r"m68ap-[A-Za-z0-9][A-Za-z0-9._-]*-rollback-20261001-[0-9]{3}"
    return native.parent, lambda name: re.fullmatch(pattern, name) is not None


def archive_verified_rollbacks(manifest, boot_mount, report_path, archive_dir,
                               keep_names, *, media_check=verify_archive_media):
    """After a clean post-run copy, archive old rollbacks before removing them."""
    boot_mount, report_path = Path(boot_mount), Path(report_path)
    archive_dir = Path(archive_dir)
    native = profile_directory(manifest, boot_mount)
    rollback_root, eligible = archive_rollback_location(manifest, native)
    if len(keep_names) != 2 or len(set(keep_names)) != 2:
        raise ValueError("keep exactly current and last-known-good rollbacks")
    if manifest["rollback_name"] not in keep_names:
        raise ValueError("current staged rollback must be retained")
    for name in keep_names:
        folder = rollback_root / name
        if (not eligible(name) or "/" in name or
                name in (".", "..") or not folder.is_dir() or
                folder.is_symlink()):
            raise ValueError("invalid retained rollback: " + name)
    if archive_dir.exists():
        raise FileExistsError(archive_dir)
    report = json.loads(report_path.read_text())
    image = report_path.parent / "data-postsession.hfs"
    data_hash = report.get("data_sha256")
    if (report.get("root_sha256") != manifest["root_sha256"] or
            report.get("data_clean_bit") is not True or
            report.get("data_fsck_exit") != 0 or
            not isinstance(data_hash, str) or len(data_hash) != 64 or
            not image.is_file() or image.stat().st_size != report.get("bytes") or
            digest(image) != data_hash):
        raise ValueError("post-run image has not passed integrity checks")
    root_source, data_source = archive_volume_sources(manifest)
    metadata = report.get("metadata", "").splitlines()
    if (f'{report["root_sha256"]}  {root_source}' not in metadata or
            f'{data_hash}  {data_source}' not in metadata):
        raise ValueError("post-run UART hashes do not match the data copy")
    media_check(boot_mount)
    for entry in manifest["files"]:
        if digest(native / entry["name"]) != entry["candidate_sha256"]:
            raise ValueError("current boot file changed: " + entry["name"])
    folders = sorted(p for p in rollback_root.iterdir()
                     if eligible(p.name) and
                     p.name not in keep_names)
    inventory = []
    for folder in folders:
        if not folder.is_dir() or folder.is_symlink():
            raise ValueError("unsafe rollback folder: " + str(folder))
        files = sorted(folder.iterdir())
        if not files or any(not p.is_file() or p.is_symlink() for p in files):
            raise ValueError("rollback contains non-file entry: " + str(folder))
        inventory.append({"name": folder.name,
                          "files": [{"name": p.name, "bytes": p.stat().st_size,
                                     "sha256": digest(p)} for p in files]})
    archive_dir.mkdir(parents=True)
    for item in inventory:
        target = archive_dir / item["name"]
        target.mkdir()
        for entry in item["files"]:
            checked_copy(rollback_root / item["name"] / entry["name"],
                         target / entry["name"], entry["sha256"])
    record = {"post_run_report": str(report_path.resolve()),
              "root_sha256": report["root_sha256"],
              "data_sha256": data_hash,
              "volume_sources": {"root": root_source, "data": data_source},
              "rollback_layout": manifest.get("archive_rollback_layout", "nested"),
              "retained": list(keep_names),
              "archived": inventory}
    manifest_path = archive_dir / "archive-manifest.json"
    with manifest_path.open("x") as output:
        json.dump(record, output, indent=2)
        output.write("\n")
        output.flush()
        os.fsync(output.fileno())
    os.sync()
    for item in inventory:
        for entry in item["files"]:
            if digest(archive_dir / item["name"] / entry["name"]) != entry["sha256"]:
                raise IOError("archive verification failed: " + item["name"])
    for item in inventory:
        folder = rollback_root / item["name"]
        for entry in item["files"]:
            source = folder / entry["name"]
            if digest(source) != entry["sha256"]:
                raise IOError("rollback changed during archive: " + str(source))
            source.unlink()
        folder.rmdir()
    os.sync()
    return {"archive": str(archive_dir), "archived_count": len(inventory),
            "retained": list(keep_names)}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--boot-mount", type=Path, required=True)
    parser.add_argument("--archive-after-check", type=Path,
                        help="successful post-run integrity report")
    parser.add_argument("--archive-dir", type=Path,
                        help="new host work directory for old rollbacks")
    parser.add_argument("--keep-rollback", action="append", default=[],
                        help="repeat for current and last-known-good rollback")
    arguments = parser.parse_args()
    manifest = json.loads(arguments.manifest.read_text())
    if arguments.archive_after_check:
        work_root = (Path(__file__).resolve().parents[1] / "work").resolve()
        if (not arguments.archive_dir or
                not arguments.archive_dir.resolve().is_relative_to(work_root)):
            parser.error("archive directory must be a new host work/ path")
        print(json.dumps(archive_verified_rollbacks(
            manifest, arguments.boot_mount, arguments.archive_after_check,
            arguments.archive_dir, arguments.keep_rollback), indent=2))
    else:
        if arguments.archive_dir or arguments.keep_rollback:
            parser.error("archive options require --archive-after-check")
        print(json.dumps(stage(manifest, arguments.boot_mount), indent=2))
