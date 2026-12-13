#!/usr/bin/env python3
"""Upload and verify a reviewed NuttX LCD Image through returning A64 FEL.

Plan-only by default. --run trains DRAM with the pinned returning SPL, then
uploads 128 KiB chunks with immediate per-chunk readback. It never executes the
Image or writes storage. The watchdog is left armed on any uncertain result.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import sys
import time

from check_pinephone_nuttx_lcd_image import ENTRY, FDT_LOAD, FLAGS, MAX_IMAGE, TEXT_OFFSET
from run_pinephone_fel_dram import trained_size, validate_spl


CHUNK_SIZE = 128 * 1024
WDT_CTRL = "0x1c20cb0"
WDT_CFG = "0x1c20cb4"
WDT_MODE = "0x1c20cb8"
WDT_RELOAD = "0x14af"
WDT_16S_MODE = "0xb1"
SPL_HEADER_ADDRESS = "0x10000"
SPL_HEADER_SIZE = 96
PREARM_DEADLINE = 30
ARMED_DEADLINE = 12


def checked_bytes(path: Path, expected_sha256: str) -> bytes:
    if not re.fullmatch(r"[0-9a-f]{64}", expected_sha256):
        raise ValueError("Expected a lowercase SHA-256 digest")
    if path.is_symlink() or not stat.S_ISREG(path.stat().st_mode):
        raise ValueError("Input must be a regular non-symlink file")
    data = path.read_bytes()  # Freeze once before any FEL command.
    if hashlib.sha256(data).hexdigest() != expected_sha256:
        raise ValueError("Input differs from the expected SHA-256")
    return data


def validate_image(data: bytes, expected_sha256: str) -> dict:
    if hashlib.sha256(data).hexdigest() != expected_sha256:
        raise ValueError("NuttX Image differs from the reviewed SHA-256")
    if not 64 <= len(data) <= MAX_IMAGE:
        raise ValueError("NuttX Image must be 64 bytes to 64 MiB")
    if data[56:60] != b"ARMd":
        raise ValueError("Missing ARM64 Linux Image magic")
    text_offset, image_size, flags = struct.unpack_from("<QQQ", data, 8)
    if text_offset != TEXT_OFFSET or flags != FLAGS:
        raise ValueError("Unexpected PinePhone LCD Image offset or flags")
    if not len(data) <= image_size <= MAX_IMAGE:
        raise ValueError("Image extent does not cover raw file within 64 MiB")
    if ENTRY + image_size > FDT_LOAD:
        raise ValueError("Image extent overlaps reviewed FDT load address")
    return {"entry_address": hex(ENTRY), "load_address": hex(ENTRY),
            "text_offset": hex(text_offset), "image_size": hex(image_size),
            "flags": hex(flags), "raw_bytes": len(data),
            "raw_sha256": expected_sha256}


def chunks(data: bytes):
    for offset in range(0, len(data), CHUNK_SIZE):
        yield offset, data[offset:offset + CHUNK_SIZE]


def is_a64_version(output: str) -> bool:
    return re.search(r"AWUSBFEX\s+soc=0*1689\(A64\)(?:\s|$)", output) is not None


def last_readl(output: str) -> int:
    matches = re.findall(r"(?m)^0x([0-9a-fA-F]{1,8})\s*$", output)
    if not matches:
        raise ValueError("No 32-bit watchdog readback")
    return int(matches[-1], 16)


def upload(tool: Path, device: str, image_data: bytes, image_sha256: str,
           spl_data: bytes, spl_sha256: str, out: Path,
           command_runner=subprocess.run) -> dict:
    if not re.fullmatch(r"[0-9]{1,3}:[0-9]{1,3}", device):
        raise ValueError("Explicit FEL USB bus:device selector required")
    contract = validate_image(image_data, image_sha256)
    validate_spl(spl_data, spl_sha256)
    out.mkdir(parents=True, exist_ok=False)
    report = {
        "schema_version": 1, "passed": False, "upload_verified": False,
        "execution_requested": False, "storage_write_requested": False,
        "device": device, "image": contract, "spl_sha256": spl_sha256,
        "chunk_size": CHUNK_SIZE, "chunks_verified": 0,
        "watchdog_state": "not-armed", "device_state": "FEL-unverified",
        "commands": [],
    }

    def checkpoint():
        staged = out / "report.json.tmp"
        staged.write_text(json.dumps(report, indent=2) + "\n")
        staged.replace(out / "report.json")

    checkpoint()

    def call(*args):
        command = [str(tool), "--dev", device, *map(str, args)]
        record = {"command": command, "outcome": "running"}
        report["commands"].append(record)
        deadline = (ARMED_DEADLINE if report["watchdog_state"] != "not-armed"
                    else PREARM_DEADLINE)
        record["deadline_seconds"] = deadline
        checkpoint()
        start = time.monotonic()
        try:
            result = command_runner(command, capture_output=True, text=True,
                                    timeout=deadline, check=False)
        except subprocess.TimeoutExpired as error:
            record.update(outcome="deadline-exceeded", device_state="unknown",
                          error=str(error))
            report["device_state"] = "unknown"
            raise
        except OSError as error:
            record.update(outcome="host-error", device_state="unknown",
                          error=str(error))
            report["device_state"] = "unknown"
            raise
        finally:
            record["elapsed_seconds"] = time.monotonic() - start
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

    def version():
        if not is_a64_version(call("version")):
            raise ValueError("Connected FEL device did not identify as A64")
        report["device_state"] = "A64-FEL"

    try:
        version()
        frozen_spl = out / "sunxi-spl.bin"
        frozen_spl.write_bytes(spl_data)
        call("spl", frozen_spl)
        version()
        header_path = out / "returned-spl-header.bin"
        call("read", SPL_HEADER_ADDRESS, str(SPL_HEADER_SIZE), header_path)
        report["dram_mib"] = trained_size(header_path.read_bytes())
        checkpoint()

        # From this point onward, a failed command may have armed the timer.
        report["watchdog_state"] = "unknown"
        mode = last_readl(call("writel", WDT_CFG, "1", "writel", WDT_MODE,
                               WDT_16S_MODE, "writel", WDT_CTRL, WDT_RELOAD,
                               "readl", WDT_MODE))
        if mode & 0xF1 != 0xB1:
            raise ValueError(f"Watchdog did not read back as 16 s enabled: 0x{mode:08x}")
        report["watchdog_state"] = "armed-16s"
        checkpoint()

        readback_hash = hashlib.sha256()
        for index, (offset, chunk) in enumerate(chunks(image_data)):
            address = ENTRY + offset
            expected = out / f"chunk-{index:04d}.bin"
            observed = out / f"readback-{index:04d}.bin"
            expected.write_bytes(chunk)
            call("writel", WDT_CTRL, WDT_RELOAD,
                 "write", hex(address), expected,
                 "read", hex(address), str(len(chunk)), observed)
            actual = observed.read_bytes()
            if actual != chunk:
                report["device_state"] = "unknown"
                raise ValueError(f"DRAM readback mismatch at chunk {index}; watchdog left armed")
            readback_hash.update(actual)
            report["chunks_verified"] += 1
            checkpoint()
        report["readback_sha256"] = readback_hash.hexdigest()
        if report["readback_sha256"] != image_sha256:
            report["device_state"] = "unknown"
            raise ValueError("Full DRAM readback hash mismatch; watchdog left armed")
        report["upload_verified"] = True
        checkpoint()

        mode = last_readl(call("writel", WDT_MODE, "0", "readl", WDT_MODE))
        if mode & 1:
            report["watchdog_state"] = "unknown"
            raise ValueError("Watchdog disable did not read back clear")
        report["watchdog_state"] = "disabled"
        checkpoint()
        version()
        report["passed"] = True
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
    finally:
        checkpoint()
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", type=Path, required=True, help="raw NuttX Image")
    parser.add_argument("--expected-image-sha256", required=True)
    parser.add_argument("--spl", type=Path, required=True)
    parser.add_argument("--expected-spl-sha256", required=True)
    parser.add_argument("--sunxi-fel", default="sunxi-fel")
    parser.add_argument("--device", help="reviewed USB bus:device; required for --run")
    parser.add_argument("--out", type=Path, help="new evidence directory; required for --run")
    parser.add_argument("--run", action="store_true")
    args = parser.parse_args()
    try:
        image_data = checked_bytes(args.image, args.expected_image_sha256)
        contract = validate_image(image_data, args.expected_image_sha256)
        spl_data = checked_bytes(args.spl, args.expected_spl_sha256)
        validate_spl(spl_data, args.expected_spl_sha256)
        if not args.run:
            print(json.dumps({"plan_only": True, "image": contract,
                              "spl_sha256": args.expected_spl_sha256,
                              "chunk_size": CHUNK_SIZE, "chunks": len(list(chunks(image_data))),
                              "requires": "explicit --run, --device and new --out",
                              "execution_requested": False}, indent=2))
            return 0
        if not args.device or not args.out:
            parser.error("--run requires --device and a new --out")
        tool = shutil.which(args.sunxi_fel)
        if not tool:
            raise ValueError("sunxi-fel executable not found")
        report = upload(Path(tool).resolve(), args.device, image_data,
                        args.expected_image_sha256, spl_data,
                        args.expected_spl_sha256, args.out.resolve())
        print(json.dumps(report, indent=2))
        return 0 if report["passed"] else 1
    except (OSError, ValueError) as error:
        print(f"FEL LCD upload: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
