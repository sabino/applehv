#!/usr/bin/env python3
"""Plan or verify a RAM-only, multiblob PinePhone FEL preload.

Manifest schema 1 has ``initializer`` with path, sha256, load_address
0x40080000 and extent_bytes equal to the Image header size. ``loads`` is an
array of name, path, sha256, load_address and page-aligned reserved_bytes;
kernel, device-tree, bootargs and each adapter are separate entries. Paths
are relative to the manifest unless absolute. The caller materializes
regular files, including any private inputs, before using this runner.

No guest executes here, and no device command is issued without --run,
--device, and a new --out.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from applehv.memory_layout import MemoryRange  # noqa: E402
from applehv.pinephone_boot_layout import (  # noqa: E402
    MIN_DRAM_BYTES, validate_boot_layout,
)
from run_pinephone_fel_dram import validate_spl  # noqa: E402
from run_pinephone_fel_lcd_upload import (  # noqa: E402
    ARMED_DEADLINE, CHUNK_SIZE, PREARM_DEADLINE, SPL_HEADER_ADDRESS,
    SPL_HEADER_SIZE, WDT_16S_MODE, WDT_CFG, WDT_CTRL, WDT_MODE, WDT_RELOAD,
    is_a64_version, last_readl, validate_image,
)


MAX_MANIFEST_BYTES = 256 * 1024
MAX_BLOB_BYTES = 128 * 1024 * 1024
NAME = re.compile(r"[a-z][a-z0-9-]*\Z")
SHA256 = re.compile(r"[0-9a-f]{64}\Z")
DEVICE = re.compile(r"[0-9]{1,3}:[0-9]{1,3}\Z")


def regular_file(raw, base=None):
    """Reject symlinks at the file and in its lexical parent chain."""
    if not isinstance(raw, (str, os.PathLike)):
        raise ValueError("Input path must be a file path")
    path = Path(raw)
    if not path.is_absolute():
        path = (Path(base) if base is not None else Path.cwd()) / path
    path = Path(os.path.abspath(path))
    current = Path(path.anchor)
    for part in path.parts[1:]:
        current = current / part
        mode = current.lstat().st_mode
        if stat.S_ISLNK(mode):
            raise ValueError(f"Input path contains a symlink: {current}")
    if not stat.S_ISREG(path.stat().st_mode):
        raise ValueError(f"Input must be a regular file: {path}")
    return path


def sha_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def number(value, label):
    if type(value) is int:
        result = value
    elif isinstance(value, str) and re.fullmatch(r"0x[0-9a-fA-F]+", value):
        result = int(value, 16)
    else:
        raise ValueError(f"{label} must be an integer or hexadecimal string")
    if not 0 <= result < 1 << 32:
        raise ValueError(f"{label} exceeds 32-bit physical address space")
    return result


def artifact(record, base, *, initializer=False):
    if not isinstance(record, dict):
        raise ValueError("Each artifact must be an object")
    name = "initializer" if initializer else record.get("name")
    if (not isinstance(name, str) or len(name) > 64 or
            not NAME.fullmatch(name) or
            (not initializer and name in ("initializer", "sunxi-spl"))):
        raise ValueError("Artifact name must use lowercase letters, digits and hyphens")
    digest = record.get("sha256")
    if not isinstance(digest, str) or not SHA256.fullmatch(digest):
        raise ValueError(f"{name} needs a lowercase SHA-256")
    path = regular_file(record.get("path"), base)
    length = path.stat().st_size
    if not 0 < length <= MAX_BLOB_BYTES:
        raise ValueError(f"{name} is outside the bounded blob size")
    if sha_file(path) != digest:
        raise ValueError(f"{name} differs from its expected SHA-256")
    address = number(record.get("load_address"), f"{name} load_address")
    if initializer:
        data = path.read_bytes()
        image = validate_image(data, digest)
        extent = number(record.get("extent_bytes"), "initializer extent_bytes")
        header_extent = int(image["image_size"], 16)
        if address != 0x40080000 or extent != header_extent:
            raise ValueError("Initializer address/extent differs from its Image header")
        size = extent
    else:
        size = number(record.get("reserved_bytes"), f"{name} reserved_bytes")
        if size < length or size & 4095:
            raise ValueError(f"{name} needs an explicit page-aligned reservation covering its file")
        image = None
    return {"name": name, "path": path, "sha256": digest,
            "load_address": address, "data_bytes": length,
            "reserved_bytes": size, "image": image}


def review(manifest_path, spl_path, spl_sha256):
    manifest_path = regular_file(manifest_path)
    if manifest_path.stat().st_size > MAX_MANIFEST_BYTES:
        raise ValueError("Manifest exceeds 256 KiB")
    manifest_bytes = manifest_path.read_bytes()
    manifest = json.loads(manifest_bytes)
    if not isinstance(manifest, dict) or manifest.get("schema_version") != 1:
        raise ValueError("Expected kernel-upload manifest schema 1")
    if not isinstance(manifest.get("loads"), list):
        raise ValueError("Manifest loads must be a list")
    initializer = artifact(manifest.get("initializer"), manifest_path.parent,
                           initializer=True)
    loads = [artifact(item, manifest_path.parent) for item in manifest["loads"]]
    names = [item["name"] for item in loads]
    if len(names) != len(set(names)) or not {"kernel", "device-tree", "bootargs"} <= set(names):
        raise ValueError("Unique kernel, device-tree and bootargs loads are required")
    bootargs = next(item for item in loads if item["name"] == "bootargs")
    tree = next(item for item in loads if item["name"] == "device-tree")
    boot_record = bootargs["path"].read_bytes()
    layout = validate_boot_layout(
        boot_record, initializer["reserved_bytes"],
        (MemoryRange(item["name"], item["load_address"], item["reserved_bytes"])
         for item in loads))
    if struct.unpack_from("<I", boot_record, 0x34)[0] != tree["data_bytes"]:
        raise ValueError("Boot device-tree length differs from actual file bytes")
    if not isinstance(spl_sha256, str) or not SHA256.fullmatch(spl_sha256):
        raise ValueError("SPL needs a lowercase SHA-256")
    spl_path = regular_file(spl_path)
    spl_data = spl_path.read_bytes()
    validate_spl(spl_data, spl_sha256)
    artifacts = [initializer, *loads]
    plan = {
        "schema_version": 1, "plan_only": True,
        "physical_executed": False, "execution_requested": False,
        "storage_write_requested": False,
        "manifest_sha256": hashlib.sha256(manifest_bytes).hexdigest(),
        "spl_sha256": spl_sha256, "image": initializer["image"],
        "chunk_size": CHUNK_SIZE,
        "artifacts": [{key: item[key] for key in
                       ("name", "sha256", "load_address", "data_bytes", "reserved_bytes")}
                      for item in artifacts],
        "layout": layout,
        "total_data_bytes": sum(item["data_bytes"] for item in artifacts),
        "total_reserved_bytes": sum(item["reserved_bytes"] for item in artifacts),
        "requires": "explicit --run, --device and new --out",
    }
    return plan, artifacts, spl_data


def freeze(path, destination, expected_sha256, expected_size):
    digest = hashlib.sha256()
    size = 0
    with path.open("rb") as source, destination.open("xb") as target:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            target.write(block)
            digest.update(block)
            size += len(block)
    if size != expected_size or digest.hexdigest() != expected_sha256:
        raise ValueError(f"Input changed while freezing: {path}")


def padded_chunks(path, data_bytes, reserved_bytes):
    with path.open("rb") as source:
        for offset in range(0, reserved_bytes, CHUNK_SIZE):
            size = min(CHUNK_SIZE, reserved_bytes - offset)
            file_bytes = min(size, max(0, data_bytes - offset))
            data = source.read(file_bytes)
            if len(data) != file_bytes:
                raise ValueError("Frozen blob became short")
            yield offset, data + bytes(size - file_bytes), file_bytes
        if source.read(1):
            raise ValueError("Frozen blob grew during upload")


def trained_dram_mib(header):
    if (len(header) != SPL_HEADER_SIZE or header[4:12] != b"eGON.FEL" or
            header[20:23] != b"SPL" or not 3 <= header[23] < 32):
        raise ValueError("SPL return/DRAM header is missing")
    size = struct.unpack_from("<I", header, 36)[0]
    if not 512 <= size <= 4096 or size % 32:
        raise ValueError(f"Trained DRAM must be at least 512 MiB: {size}")
    return size


def upload(tool, device, manifest_path, spl_path, spl_sha256, out,
           command_runner=subprocess.run):
    if not isinstance(device, str) or not DEVICE.fullmatch(device):
        raise ValueError("Explicit FEL USB bus:device selector required")
    plan, artifacts, spl_data = review(manifest_path, spl_path, spl_sha256)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=False)
    frozen_dir = out / "frozen"
    frozen_dir.mkdir()
    frozen = {}
    for item in artifacts:
        target = frozen_dir / (item["name"] + ".bin")
        freeze(item["path"], target, item["sha256"], item["data_bytes"])
        frozen[item["name"]] = target
    spl_frozen = frozen_dir / "sunxi-spl.bin"
    freeze(regular_file(spl_path), spl_frozen, spl_sha256, len(spl_data))
    report = {
        **plan, "plan_only": False, "passed": False, "upload_verified": False,
        "device": device, "dram_required_mib": MIN_DRAM_BYTES // (1024 * 1024),
        "watchdog_state": "not-armed", "device_state": "FEL-unverified",
        "chunks_verified": 0, "commands": [], "artifact_results": [],
    }

    def checkpoint():
        staged = out / "report.json.tmp"
        staged.write_text(json.dumps(report, indent=2) + "\n")
        staged.replace(out / "report.json")

    def call(*args):
        command = [str(tool), "--dev", device, *map(str, args)]
        record = {"command": command, "outcome": "running"}
        report["commands"].append(record)
        deadline = (ARMED_DEADLINE if report["watchdog_state"] != "not-armed"
                    else PREARM_DEADLINE)
        record["deadline_seconds"] = deadline
        checkpoint()
        started = time.monotonic()
        try:
            result = command_runner(command, capture_output=True, text=True,
                                    timeout=deadline, check=False)
        except (OSError, subprocess.TimeoutExpired) as error:
            record.update(outcome="host-or-deadline-error", error=str(error),
                          device_state="unknown")
            report["device_state"] = "unknown"
            raise
        finally:
            record["elapsed_seconds"] = time.monotonic() - started
            checkpoint()
        record.update(returncode=result.returncode, stdout=result.stdout,
                      stderr=result.stderr,
                      outcome="returned" if result.returncode == 0 else "tool-error")
        if result.returncode:
            record["device_state"] = "unknown"
            report["device_state"] = "unknown"
            checkpoint()
            raise RuntimeError(f"FEL {args[0]} returned {result.returncode}; no further commands")
        checkpoint()
        return result.stdout

    try:
        if not is_a64_version(call("version")):
            raise ValueError("Connected FEL device did not identify as A64")
        report["device_state"] = "A64-FEL"
        call("spl", spl_frozen)
        if not is_a64_version(call("version")):
            raise ValueError("SPL did not return to A64 FEL")
        header = out / "returned-spl-header.bin"
        call("read", SPL_HEADER_ADDRESS, str(SPL_HEADER_SIZE), header)
        dram_mib = trained_dram_mib(header.read_bytes())
        report["dram_mib"] = dram_mib
        checkpoint()

        # A timeout while arming may have reached the device: leave it alone.
        report["watchdog_state"] = "unknown"
        mode = last_readl(call("writel", WDT_CFG, "1", "writel", WDT_MODE,
                               WDT_16S_MODE, "writel", WDT_CTRL, WDT_RELOAD,
                               "readl", WDT_MODE))
        if mode & 0xF1 != 0xB1:
            raise ValueError("Watchdog did not read back as 16 s enabled")
        report["watchdog_state"] = "armed-16s"
        checkpoint()

        expected_file = out / "chunk.bin"
        observed_file = out / "readback.bin"
        for item in artifacts:
            result = {key: item[key] for key in
                      ("name", "sha256", "load_address", "data_bytes", "reserved_bytes")}
            result.update(chunks_verified=0, data_readback_sha256=None,
                          reserved_readback_sha256=None, padding_verified_bytes=0)
            report["artifact_results"].append(result)
            checkpoint()
            data_hash = hashlib.sha256()
            reserved_hash = hashlib.sha256()
            expected_reserved_hash = hashlib.sha256()
            for offset, chunk, file_bytes in padded_chunks(
                    frozen[item["name"]], item["data_bytes"], item["reserved_bytes"]):
                address = item["load_address"] + offset
                expected_file.write_bytes(chunk)
                observed_file.unlink(missing_ok=True)
                call("writel", WDT_CTRL, WDT_RELOAD, "write", hex(address),
                     expected_file, "read", hex(address), str(len(chunk)),
                     observed_file)
                actual = observed_file.read_bytes()
                if actual != chunk:
                    report["device_state"] = "unknown"
                    raise ValueError(f"Readback mismatch: {item['name']} + {offset:#x}; watchdog left armed")
                expected_reserved_hash.update(chunk)
                data_hash.update(actual[:file_bytes])
                reserved_hash.update(actual)
                result["padding_verified_bytes"] += len(chunk) - file_bytes
                result["chunks_verified"] += 1
                report["chunks_verified"] += 1
                checkpoint()
            result["data_readback_sha256"] = data_hash.hexdigest()
            result["reserved_readback_sha256"] = reserved_hash.hexdigest()
            if (result["data_readback_sha256"] != item["sha256"] or
                    result["reserved_readback_sha256"] != expected_reserved_hash.hexdigest()):
                report["device_state"] = "unknown"
                raise ValueError(f"Full readback hash mismatch: {item['name']}; watchdog left armed")
            result["verified"] = True
            checkpoint()
        report["upload_verified"] = True
        checkpoint()

        mode = last_readl(call("writel", WDT_MODE, "0", "readl", WDT_MODE))
        if mode & 1:
            report["watchdog_state"] = "unknown"
            raise ValueError("Watchdog disable did not read back clear")
        report["watchdog_state"] = "disabled"
        checkpoint()
        if not is_a64_version(call("version")):
            raise ValueError("FEL device identity changed after upload")
        report["device_state"] = "A64-FEL"
        report["passed"] = True
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
    finally:
        checkpoint()
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--spl", type=Path, required=True)
    parser.add_argument("--expected-spl-sha256", required=True)
    parser.add_argument("--sunxi-fel", default="sunxi-fel")
    parser.add_argument("--device", help="reviewed USB bus:device; required for --run")
    parser.add_argument("--out", type=Path, help="new evidence directory; required for --run")
    parser.add_argument("--run", action="store_true")
    args = parser.parse_args()
    try:
        if not args.run:
            plan, _, _ = review(args.manifest, args.spl, args.expected_spl_sha256)
            print(json.dumps(plan, indent=2))
            return 0
        if not args.device or not args.out:
            parser.error("--run requires --device and a new --out")
        tool = shutil.which(args.sunxi_fel)
        if not tool:
            raise ValueError("sunxi-fel executable not found")
        report = upload(Path(tool).resolve(), args.device, args.manifest,
                        args.spl, args.expected_spl_sha256, args.out)
        print(json.dumps(report, indent=2))
        return 0 if report["passed"] else 1
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"FEL kernel upload: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
