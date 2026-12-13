#!/usr/bin/env python3
"""Build the visible PinePhone boot selector and its guarded U-Boot router.

The generated router reads one validated word from A64 RTC GP_DATA_REG0,
clears it before any selected profile runs, and otherwise boots a hash-checked
FIT containing the selector and board DTB.  The reviewed Jumpdrive command is
the final fallback.  This builder only creates regular files in a new output
directory.
"""

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "scripts"))
from build_jumpdrive_native_selector import (  # noqa: E402
    JUMPDRIVE_SHA256,
    command_from_legacy,
)
from build_pinephone_uboot_bundle import legacy_script  # noqa: E402
from applehv.uboot_guard import crc32_guard  # noqa: E402


RECORD_ADDRESS = 0x01F00100
FIT_ADDRESS = 0x44000000
SCRIPT_ADDRESS = 0x4F800000
FIT_PATH = "/selector/applehv-selector.itb"


def digest(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def record(code):
    if not isinstance(code, str) or len(code) != 1 or ord(code) > 0xff:
        raise ValueError("selection code must be one byte")
    value = ord(code)
    return 0xA5 | (value << 8) | ((~value & 0xff) << 16) | (0x5A << 24)


RECORDS = {code: record(code) for code in "3MNRF"}
TRIAL_RECORD = record("T")
PROFILES = {
    "3": ("iphone313", "/profiles/iphone313/native.guarded.scr"),
    "M": ("m68ap", "/profiles/m68ap/native.guarded.scr"),
    "N": ("n45", "/native/native.guarded.scr"),
}


def validated_profile_paths(paths=None):
    paths = {code: value[1] for code, value in PROFILES.items()} if paths is None else dict(paths)
    if set(paths) != set(PROFILES):
        raise ValueError("all profile paths are required")
    for code, path in paths.items():
        if (not isinstance(path, str) or
                not ((code == "N" and path == "/native/native.guarded.scr") or
                     re.fullmatch(r"/profiles/[A-Za-z0-9][A-Za-z0-9._-]*/native\.guarded\.scr", path))):
            raise ValueError("unsafe profile route: " + code)
    if len(set(paths.values())) != len(paths):
        raise ValueError("profile routes must be distinct")
    return paths


def fit_source():
    return """/dts-v1/;

/ {
    description = "AppleHV PinePhone visible selector";
    #address-cells = <1>;

    images {
        kernel {
            description = "AppleHV NuttX selector";
            data = /incbin/("Image.gz");
            type = "kernel";
            arch = "arm64";
            os = "linux";
            compression = "gzip";
            load = <0x40080000>;
            entry = <0x40080000>;
            hash-1 { algo = "sha256"; };
        };
        fdt {
            description = "PinePhone 1.2 device tree";
            data = /incbin/("board.dtb");
            type = "flat_dt";
            arch = "arm64";
            compression = "none";
            load = <0x4fa00000>;
            hash-1 { algo = "sha256"; };
        };
    };

    configurations {
        default = "selector";
        selector {
            description = "AppleHV visible selector";
            kernel = "kernel";
            fdt = "fdt";
        };
    };
};
"""


def _route_lines(code, path, size, payload=None):
    if (code not in PROFILES and code != "T") or not 0 < size < 0x10000:
        raise ValueError("invalid profile route")
    if code == "T" and (payload is None or re.fullmatch(
            r"/profiles/[A-Za-z0-9][A-Za-z0-9._-]*/native\.guarded\.scr", path) is None):
        raise ValueError("invalid trial profile route")
    size_guard = f'test "${{filesize}}" = "{size:x}"'
    if payload is not None:
        if not isinstance(payload, bytes) or len(payload) != size:
            raise ValueError("profile bytes differ from declared size")
        size_guard += " && " + crc32_guard(SCRIPT_ADDRESS, payload)
    return [
        f'if test "${{ahv_route}}" = "{code}"; then',
        f"  echo AppleHV selector: route {PROFILES[code][0] if code in PROFILES else 'trial'}",
        f"  if fatload mmc 1:3 0x{SCRIPT_ADDRESS:x} {path}; then",
        f'    if {size_guard}; then',
        "      setenv devtype mmc",
        "      setenv devnum 1",
        "      setenv distro_bootpart 3",
        "      echo AppleHV selector: profile recovery armed",
        f"      mw.l 0x{RECORD_ADDRESS:x} 0x{RECORDS['F']:08x}",
        f"      source 0x{SCRIPT_ADDRESS:x}",
        "      echo AppleHV selector: selected profile returned",
        "    else",
        "      echo AppleHV selector: selected profile size rejected",
        "    fi",
        "  fi",
        "fi",
    ]


def router_command(jumpdrive_command, fit_size, profile_sizes, *,
                   recovery_media="sd", profile_payloads=None, trial_profile=None,
                   profile_paths=None):
    if not 0 < fit_size < 0x4000000:
        raise ValueError("selector FIT size is invalid")
    if set(profile_sizes) != set(PROFILES):
        raise ValueError("all profile sizes are required")
    if recovery_media not in ("sd", "emmc"):
        raise ValueError("invalid recovery media")
    paths = validated_profile_paths(profile_paths)
    if recovery_media == "sd" and paths != validated_profile_paths():
        raise ValueError("custom profile routes require the eMMC router")
    if profile_payloads is not None and set(profile_payloads) != set(PROFILES):
        raise ValueError("all profile payloads are required")
    lines = [
        "echo AppleHV visible selector router",
        "setenv ahv_route selector",
    ]
    for code in "3MNRF":
        lines.append(
            f"if itest.l *0x{RECORD_ADDRESS:x} == 0x{RECORDS[code]:08x}; "
            f"then setenv ahv_route {code}; fi")
    if trial_profile is not None:
        lines.append(f"if itest.l *0x{RECORD_ADDRESS:x} == 0x{TRIAL_RECORD:08x}; "
                     "then setenv ahv_route T; fi")
    selected = ('test "${ahv_route}" = "3" || test "${ahv_route}" = "M" || '
                'test "${ahv_route}" = "N"')
    if trial_profile is not None:
        selected += ' || test "${ahv_route}" = "T"'
    lines += [
        'if test "${ahv_route}" = "F"; then',
        "  echo AppleHV selector: previous selector failed - recovery",
        f"  mw.l 0x{RECORD_ADDRESS:x} 0",
        "fi",
        'if test "${ahv_route}" = "R"; then',
        "  echo AppleHV selector: recovery selected",
        f"  mw.l 0x{RECORD_ADDRESS:x} 0",
        "fi",
        'if ' + selected + '; then',
        "  echo AppleHV selector: consuming validated choice",
        f"  mw.l 0x{RECORD_ADDRESS:x} 0",
        "fi",
    ]
    for code in "3MN":
        payload = None if profile_payloads is None else profile_payloads[code]
        lines += _route_lines(code, paths[code], profile_sizes[code], payload)
    if trial_profile is not None:
        path, payload = trial_profile
        lines += _route_lines("T", path, len(payload), payload)
    lines += [
        'if test "${ahv_route}" = "selector"; then',
        "  echo AppleHV selector: loading visible menu",
        f"  mw.l 0x{RECORD_ADDRESS:x} 0x{RECORDS['F']:08x}",
        f"  if fatload mmc 1:3 0x{FIT_ADDRESS:x} {FIT_PATH}; then",
        f'    if test "${{filesize}}" = "{fit_size:x}"; then',
        "      echo AppleHV selector: FIT loaded - watchdog armed",
        "      mw.l 0x01c20cb4 0x1",
        "      mw.l 0x01c20cb8 0xb1",
        "      mw.l 0x01c20cb0 0x14af",
        f"      bootm 0x{FIT_ADDRESS:x}#selector",
        "      echo AppleHV selector: FIT returned - recovery",
        "    else",
        "      echo AppleHV selector: FIT size rejected - recovery",
        "    fi",
        "  fi",
        "fi",
        f"mw.l 0x{RECORD_ADDRESS:x} 0",
        "mw.l 0x01c20cb8 0",
        "echo AppleHV selector: starting Jumpdrive",
        "setenv devtype mmc",
        "setenv devnum " + ("1" if recovery_media == "emmc" else "0"),
        "setenv distro_bootpart " + ("3" if recovery_media == "emmc" else "1"),
    ]
    return "\n".join(lines) + "\n" + jumpdrive_command


def build(jumpdrive_script, image, board_dtb, profile_scripts, mkimage, output):
    output = Path(output)
    if output.exists():
        raise FileExistsError(output)
    inputs = {
        "jumpdrive": Path(jumpdrive_script),
        "image": Path(image),
        "board_dtb": Path(board_dtb),
        **{code: Path(path) for code, path in profile_scripts.items()},
    }
    if any(not path.is_file() or path.is_symlink() for path in inputs.values()):
        raise ValueError("all inputs must be regular non-symlink files")
    jumpdrive_blob = inputs["jumpdrive"].read_bytes()
    if digest(inputs["jumpdrive"]) != JUMPDRIVE_SHA256:
        raise ValueError("Jumpdrive script differs from reviewed original")
    jumpdrive_command = command_from_legacy(jumpdrive_blob)
    profile_sizes = {}
    for code in PROFILES:
        command_from_legacy(inputs[code].read_bytes())
        profile_sizes[code] = inputs[code].stat().st_size

    mkimage = Path(mkimage)
    if not mkimage.is_file() or not os.access(mkimage, os.X_OK):
        raise ValueError("mkimage is not executable")
    output.mkdir(parents=True)
    shutil.copyfile(inputs["image"], output / "Image")
    (output / "Image.gz").write_bytes(
        gzip.compress(inputs["image"].read_bytes(), compresslevel=9, mtime=0))
    shutil.copyfile(inputs["board_dtb"], output / "board.dtb")
    (output / "selector.its").write_text(fit_source(), encoding="ascii")
    environment = dict(os.environ)
    environment["SOURCE_DATE_EPOCH"] = "0"
    subprocess.run([str(mkimage.resolve()), "-f", "selector.its",
                    "applehv-selector.itb"], cwd=output, env=environment,
                   check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                   text=True)
    fit = output / "applehv-selector.itb"
    command = router_command(jumpdrive_command, fit.stat().st_size,
                             profile_sizes)
    router = legacy_script(command)
    (output / "boot.jumpdrive.scr").write_bytes(jumpdrive_blob)
    (output / "boot.selector.cmd").write_text(command, encoding="ascii")
    (output / "boot.selector.scr").write_bytes(router)
    report = {
        "schema_version": 1,
        "record": {
            "kind": "A64 RTC GP_DATA_REG0",
            "address": hex(RECORD_ADDRESS),
            "values": {code: hex(value) for code, value in RECORDS.items()},
            "consumed_before_profile": True,
        },
        "jumpdrive_sha256": digest(inputs["jumpdrive"]),
        "image_sha256": digest(output / "Image"),
        "image_gzip_bytes": (output / "Image.gz").stat().st_size,
        "image_gzip_sha256": digest(output / "Image.gz"),
        "board_dtb_sha256": digest(output / "board.dtb"),
        "fit_bytes": fit.stat().st_size,
        "fit_sha256": digest(fit),
        "router_bytes": len(router),
        "router_sha256": hashlib.sha256(router).hexdigest(),
        "profiles": {
            PROFILES[code][0]: {
                "path": PROFILES[code][1],
                "bytes": profile_sizes[code],
                "sha256": digest(inputs[code]),
            } for code in PROFILES
        },
        "fit_hash_algorithm": "sha256",
        "default": "iphone313 after 12 seconds",
        "profile_reset_route": "one-shot Jumpdrive recovery",
        "storage_written": False,
        "physical_executed": False,
    }
    (output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jumpdrive-script", type=Path, required=True)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--board-dtb", type=Path, required=True)
    parser.add_argument("--iphone313-script", type=Path, required=True)
    parser.add_argument("--m68-script", type=Path, required=True)
    parser.add_argument("--n45-script", type=Path, required=True)
    parser.add_argument("--mkimage", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    report = build(args.jumpdrive_script, args.image, args.board_dtb,
                   {"3": args.iphone313_script, "M": args.m68_script,
                    "N": args.n45_script}, args.mkimage, args.out)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
