#!/usr/bin/env python3
"""Run a verified FEL LCD Image under WDT and recover its SRAM journal.

Plan-only unless --run is supplied. The Image must already have passed the
chunked upload/readback runner on this USB device. This runner never uploads
or executes an unverified Image and never writes flash storage.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import time

from check_pinephone_nuttx_lcd_image import ENTRY
from decode_pinephone_sram_boot_log import decode


JOURNAL_ADDRESSES = ("0x12000", "0x28000")
JOURNAL_SIZE = 4096
RECOVERY_DEADLINE = 24
FEL_COMMAND_DEADLINE = 5
WDT_SECONDS = 16


def checked_upload(path: Path, expected_sha256: str, device: str) -> dict:
    if not re.fullmatch(r"[0-9a-f]{64}", expected_sha256):
        raise ValueError("Expected a lowercase image SHA-256")
    if not re.fullmatch(r"[0-9]{1,3}:[0-9]{1,3}", device):
        raise ValueError("Explicit USB bus:device selector required")
    if path.is_symlink() or not stat.S_ISREG(path.stat().st_mode):
        raise ValueError("Upload report must be a regular non-symlink file")
    upload = json.loads(path.read_text())
    image = upload.get("image", {})
    if (upload.get("passed") is not True or
            upload.get("upload_verified") is not True or
            upload.get("watchdog_state") != "disabled" or
            upload.get("device") != device or
            upload.get("execution_requested") is not False or
            upload.get("storage_write_requested") is not False or
            image.get("raw_sha256") != expected_sha256 or
            image.get("entry_address") != hex(ENTRY) or
            image.get("load_address") != hex(ENTRY)):
        raise ValueError("Upload report does not prove the reviewed Image on this device")
    return upload


def checked_port(port: str) -> str:
    if not re.fullmatch(r"[0-9]+-[0-9]+(?:\.[0-9]+)*", port):
        raise ValueError("Explicit USB port path such as 3-1.2 required")
    return port


def identity(usb_root: Path, port: str) -> tuple[str, str, str]:
    usb = usb_root / checked_port(port)
    vendor = usb.joinpath("idVendor").read_text().strip().lower()
    product = usb.joinpath("idProduct").read_text().strip().lower()
    bus = usb.joinpath("busnum").read_text().strip().zfill(3)
    dev = usb.joinpath("devnum").read_text().strip().zfill(3)
    if (vendor, product) != ("1f3a", "efe8"):
        raise ValueError("USB port no longer identifies as A64 FEL")
    if not bus.isdigit() or not dev.isdigit():
        raise ValueError("Invalid USB bus/device state")
    return bus, dev, f"{bus}:{dev}"


def is_a64_version(output: str) -> bool:
    return re.search(r"AWUSBFEX\s+soc=0*1689\(A64\)(?:\s|$)", output) is not None


def run_guarded(tool: Path, upload_path: Path, expected_sha256: str,
                device: str, port: str, journal_address: str, out: Path,
                *, usb_root: Path = Path("/sys/bus/usb/devices"),
                command_runner=subprocess.run, monotonic=time.monotonic,
                sleep=time.sleep, camera: Path | None = None,
                camera_runner=subprocess.Popen) -> dict:
    checked_upload(upload_path, expected_sha256, device)
    checked_port(port)
    if journal_address not in JOURNAL_ADDRESSES:
        raise ValueError("Explicit reviewed SRAM journal address required")
    bus, initial_dev, current = identity(usb_root, port)
    if current != device:
        raise ValueError("USB port/device changed since the verified upload")
    if camera is not None:
        info = camera.stat()
        if not stat.S_ISCHR(info.st_mode):
            raise ValueError("Camera must be a character device")
        if not shutil.which("ffmpeg"):
            raise ValueError("ffmpeg executable not found")

    out.mkdir(parents=True, exist_ok=False)
    report = {
        "schema_version": 1, "passed": False, "upload_report": str(upload_path),
        "image_sha256": expected_sha256, "initial_device": device,
        "usb_port": port, "journal_address": journal_address,
        "journal_bytes": JOURNAL_SIZE, "watchdog_seconds": WDT_SECONDS,
        "storage_write_requested": False, "execution_requested": False,
        "recovered": False, "sram_restored": False,
        "device_state": "A64-FEL", "commands": [],
    }

    def checkpoint():
        staged = out / "report.json.tmp"
        staged.write_text(json.dumps(report, indent=2) + "\n")
        staged.replace(out / "report.json")

    checkpoint()
    camera_process = None
    camera_log = None

    def call(*args):
        command = [str(tool), "--dev", current, *map(str, args)]
        row = {"command": command, "outcome": "running"}
        report["commands"].append(row)
        checkpoint()
        started = monotonic()
        try:
            result = command_runner(command, capture_output=True, text=True,
                                    timeout=FEL_COMMAND_DEADLINE, check=False)
        except (OSError, subprocess.TimeoutExpired) as error:
            row.update(outcome="transport-unknown", error=str(error))
            report["device_state"] = "unknown"
            raise
        finally:
            row["elapsed_seconds"] = monotonic() - started
            checkpoint()
        row.update(returncode=result.returncode, stdout=result.stdout,
                   stderr=result.stderr,
                   outcome="returned" if result.returncode == 0 else "tool-error")
        if result.returncode:
            report["device_state"] = "unknown"
            checkpoint()
            raise RuntimeError(f"FEL {args[0]} returned {result.returncode}; no retry")
        checkpoint()
        return result.stdout

    try:
        if not is_a64_version(call("version")):
            raise ValueError("A64 FEL version not confirmed")
        saved = out / "sram-original.bin"
        call("read", journal_address, str(JOURNAL_SIZE), saved)
        original = saved.read_bytes()
        if len(original) != JOURNAL_SIZE:
            raise ValueError("Short SRAM backup; no seed or execution")
        report["sram_original_sha256"] = hashlib.sha256(original).hexdigest()
        if camera is not None:
            camera_log = (out / "camera.log").open("w")
            camera_process = camera_runner([
                "ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "v4l2",
                "-video_size", "1280x720", "-i", str(camera), "-t", "21",
                "-vf", "fps=4", "-q:v", "3", str(out / "frame-%03d.jpg")],
                stdout=camera_log, stderr=camera_log)
            sleep(1)

        zero = out / "zero.bin"
        zero.write_bytes(bytes(JOURNAL_SIZE))
        call("write", journal_address, zero)
        seeded = out / "sram-seeded.bin"
        call("read", journal_address, str(JOURNAL_SIZE), seeded)
        if seeded.read_bytes() != bytes(JOURNAL_SIZE):
            raise ValueError("SRAM zero seed did not read back exactly")
        report["sram_seed_verified"] = True
        checkpoint()

        started = monotonic()
        report["execution_requested"] = True
        checkpoint()
        call("writel", "0x1c20cb4", "1", "writel", "0x1c20cb8", "0xb1",
             "writel", "0x1c20cb0", "0x14af", "reset64", hex(ENTRY))
        last_state = initial_dev
        events = []
        while monotonic() - started < RECOVERY_DEADLINE:
            try:
                new_bus, new_dev, new_device = identity(usb_root, port)
                if new_bus != bus:
                    raise ValueError("USB bus changed during recovery")
                state = new_dev
            except FileNotFoundError:
                state = "absent"
                new_device = None
            if state != last_state:
                events.append({"elapsed_seconds": monotonic() - started,
                               "state": state})
                last_state = state
                report["recovery_events"] = events
                checkpoint()
            if new_device is not None and new_device != device:
                current = new_device
                sleep(0.3)
                break
            sleep(0.1)
        report["recovery_elapsed_seconds"] = monotonic() - started
        report["recovery_events"] = events
        checkpoint()
        if current == device:
            report["device_state"] = "unknown"
            raise RuntimeError("Watchdog recovery deadline exceeded")
        if not is_a64_version(call("version")):
            report["device_state"] = "unknown"
            raise ValueError("Recovered port did not answer as A64 FEL")
        report["recovered"] = True
        report["new_device"] = current
        checkpoint()

        raw = out / "sram-log.bin"
        call("read", journal_address, str(JOURNAL_SIZE), raw)
        decoded = decode(raw.read_bytes(), journal_address=int(journal_address, 16))
        (out / "decoded.json").write_text(json.dumps(decoded, indent=2) + "\n")
        (out / "console.txt").write_text(decoded["console_text"])
        report["journal_sha256"] = decoded["dump_sha256"]
        report["latest_stage"] = decoded["header"]["latest_stage"]
        checkpoint()

        # Restore only after verified new FEL identity and a complete journal.
        call("write", journal_address, saved)
        restored = out / "sram-restored.bin"
        call("read", journal_address, str(JOURNAL_SIZE), restored)
        report["sram_restored"] = restored.read_bytes() == original
        if not report["sram_restored"]:
            raise ValueError("SRAM restoration readback mismatch")
        report["passed"] = True
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
    finally:
        if camera_process is not None:
            try:
                camera_process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                camera_process.terminate()
                camera_process.wait(timeout=5)
            report["camera_returncode"] = camera_process.returncode
        if camera_log is not None:
            camera_log.close()
        checkpoint()
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--upload", type=Path, required=True,
                        help="passing chunked FEL upload report.json")
    parser.add_argument("--image-sha256", required=True)
    parser.add_argument("--device", required=True, help="current USB bus:device")
    parser.add_argument("--port", required=True, help="stable sysfs USB port, e.g. 3-1.2")
    parser.add_argument("--journal-address", choices=JOURNAL_ADDRESSES, required=True)
    parser.add_argument("--sunxi-fel", default="sunxi-fel")
    parser.add_argument("--camera", type=Path, help="optional V4L2 camera character device")
    parser.add_argument("--out", type=Path, help="new evidence directory")
    parser.add_argument("--run", action="store_true")
    args = parser.parse_args()
    try:
        checked_upload(args.upload, args.image_sha256, args.device)
        checked_port(args.port)
        if not args.run:
            print(json.dumps({
                "plan_only": True, "image_sha256": args.image_sha256,
                "device": args.device, "port": args.port,
                "journal_address": args.journal_address,
                "watchdog_seconds": WDT_SECONDS,
                "camera": str(args.camera) if args.camera else None,
                "execution_requested": False,
            }, indent=2))
            return 0
        if args.out is None:
            parser.error("--run requires a new --out directory")
        tool = shutil.which(args.sunxi_fel)
        if not tool:
            raise ValueError("sunxi-fel executable not found")
        report = run_guarded(Path(tool).resolve(), args.upload.resolve(),
                             args.image_sha256, args.device, args.port,
                             args.journal_address, args.out.resolve(), camera=args.camera)
        print(json.dumps({k: v for k, v in report.items() if k != "commands"}, indent=2))
        return 0 if report["passed"] else 1
    except (OSError, ValueError) as error:
        print(f"FEL guarded LCD: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
