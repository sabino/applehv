"""Classify a bounded native display capture without changing guest inputs."""

import argparse
import hashlib
import json
from pathlib import Path


def _read_frame(directory: Path, checkpoint: dict, key: str, size: int) -> bytes:
    frame = (directory / checkpoint[key]).read_bytes()
    if len(frame) != size:
        raise ValueError(f"{key} frame has {len(frame)} bytes, expected {size}")
    if hashlib.sha256(frame).hexdigest() != checkpoint[f"{key}_sha256"]:
        raise ValueError(f"{key} frame hash does not match capture report")
    return frame


def check_capture(report_path: Path, width: int = 320, height: int = 480) -> dict:
    if width <= 0 or height <= 0:
        raise ValueError("frame dimensions must be positive")
    report = json.loads(report_path.read_text())
    if not report.get("inputs_unchanged") or report.get("physical_pinephone_executed"):
        raise ValueError("capture did not preserve its private inputs")
    if report.get("gdb_exit_code") != 0 or report.get("qemu_exit_code") != 0:
        raise ValueError("capture did not exit cleanly")

    checkpoints = report["checkpoints"]
    if len(checkpoints) < 2:
        raise ValueError("need a visible frame before the blank")
    sequences = [entry["sequence"] for entry in checkpoints]
    if any(b <= a for a, b in zip(sequences, sequences[1:])):
        raise ValueError("display sequences are not increasing")
    blank_index = next(
        (index for index, entry in enumerate(checkpoints)
         if int(entry["selected_surface"], 16) == 0), None
    )
    if blank_index is None or blank_index == 0:
        raise ValueError("no visible-to-null surface transition")

    before, blank = checkpoints[blank_index - 1:blank_index + 1]
    if int(before["selected_surface"], 16) == 0:
        raise ValueError("preceding surface was already null")
    if blank["swap_flags"] != {
        "0xc": "0x0", "0x7c": "0x80000007",
        "0x80": "0x80000007", "0x84": "0xff000000",
    }:
        raise ValueError("blank has an unexpected swap command")
    if any(int(value, 16) != 1 for value in blank["power_fields"].values()):
        raise ValueError("display power fields were not all enabled")

    size = width * height * 4
    previous_scanout = _read_frame(report_path.parent, before, "scanout", size)
    previous_default = _read_frame(report_path.parent, before, "default", size)
    blank_scanout = _read_frame(report_path.parent, blank, "scanout", size)
    blank_default = _read_frame(report_path.parent, blank, "default", size)
    if previous_scanout != previous_default or blank_default != previous_default:
        raise ValueError("setup backing was not preserved across the blank")
    if blank_scanout != b"\x00\x00\x00\xff" * (width * height):
        raise ValueError("null-surface scanout is not opaque black")
    if previous_scanout == blank_scanout:
        raise ValueError("no visible scanout change")

    return {
        "first_null_sequence": blank["sequence"],
        "previous_sequence": before["sequence"],
        "opaque_black_scanout": True,
        "default_backing_preserved": True,
        "power_fields_enabled": True,
        "inputs_unchanged": True,
        "scanout_sha256": blank["scanout_sha256"],
        "default_sha256": blank["default_sha256"],
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("--width", type=int, default=320)
    parser.add_argument("--height", type=int, default=480)
    args = parser.parse_args()
    print(json.dumps(check_capture(args.report, args.width, args.height), indent=2))


if __name__ == "__main__":
    main()
