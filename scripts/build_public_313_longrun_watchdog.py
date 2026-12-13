#!/usr/bin/env python3
"""Clear the 7E18 timed watchdog in a checked private phone profile."""

from __future__ import annotations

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
                    '424bbb20a84577bd2c13e5ca2a6f359a3453a8471f86efed9b207596db7bc691')
parser.add_argument('--source-script-sha256', default=
                    '2a10e3d89bd6bda5b0154c457e8fee849e8f2198d8510e8601c50cba313c8af0')
args = parser.parse_args()
SOURCE, OUTPUT = args.source.resolve(), args.out.resolve()
work_root = (ROOT / 'work').resolve()
if not SOURCE.is_relative_to(work_root) or not OUTPUT.is_relative_to(work_root):
    parser.error('source and output must be beneath ignored work/')

sys.path.insert(0, str(ROOT / "scripts"))
from build_jumpdrive_native_selector import command_from_legacy  # noqa: E402
from build_pinephone_uboot_bundle import legacy_script  # noqa: E402


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def require(value: bool, message: str) -> None:
    if not value:
        raise RuntimeError(message)


def main() -> None:
    require(not OUTPUT.exists(), f"output already exists: {OUTPUT}")
    require(digest(SOURCE / "manifest.json") == args.source_manifest_sha256,
            "source manifest changed")
    source_manifest = json.loads((SOURCE / 'manifest.json').read_text())
    for item in source_manifest['files']:
        require(digest(SOURCE / item['name']) == item['sha256'],
                'source file hash differs: ' + item['name'])
    require(digest(SOURCE / "native.guarded.scr") == args.source_script_sha256,
            "source boot script changed")
    shutil.copytree(SOURCE, OUTPUT)

    old_command = command_from_legacy((SOURCE / "native.guarded.scr").read_bytes())
    armed = """echo AppleHV watchdog: 16 second recovery window
mw.l 0x01c20cb4 0x1
mw.l 0x01c20cb8 0xb1
mw.l 0x01c20cb0 0x14af
"""
    disabled = """echo AppleHV watchdog: disabled for long-run test
mw.l 0x01c20cb4 0
mw.l 0x01c20cb8 0
"""
    require(old_command.count(armed) == 1, "watchdog arming sequence differs")
    command = old_command.replace(armed, disabled)
    require("mw.l 0x01c20cb8 0xb1" not in command, "watchdog remains enabled")
    require("mw.l 0x01c20cb0 0x14af" not in command, "watchdog restart remains")
    require(command.rstrip().endswith("booti 0x40080000 - 0x4fa00000"),
            "boot target changed")
    script = legacy_script(command)
    (OUTPUT / "native.guarded.cmd").write_text(command, encoding="ascii")
    (OUTPUT / "native.guarded.scr").write_bytes(script)
    require(command_from_legacy(script) == command, "boot script round trip failed")

    manifest_path = OUTPUT / "manifest.json"
    manifest = json.loads(manifest_path.read_text())
    manifest["profile"] = "iphone313-stage4-runtime-activation-longrun"
    manifest["delayed_bsd_reboot_seconds"] = None
    manifest["watchdog_irq_cutoff_seconds"] = None
    manifest["independent_watchdog_script_configured"] = False
    manifest["recovery_limit"] = (
        "The 7E18 profile explicitly clears the A64 watchdog configuration and "
        "mode before booti. It has no timed reset; recovery requires an explicit "
        "reset or power cycle, after which the selector one-shot recovery route "
        "starts Jumpdrive."
    )
    watchdog = manifest["watchdog_irq_recovery"]
    watchdog["configuration_planned"] = False
    watchdog["petting_planned"] = False
    watchdog["cutoff_seconds"] = None
    watchdog["nominal_latest_watchdog_expiry_seconds_after_init"] = None
    watchdog["payload_present_but_inactive"] = True
    watchdog["inactive_guard"] = (
        "The module pets only when A64 WDOG_CFG is 1 and WDOG_MODE is 0xb1; "
        "this profile writes both registers to zero."
    )
    manifest["watchdog_script"] = {
        "armed": False,
        "cfg_write": "mw.l 0x01c20cb4 0",
        "mode_write": "mw.l 0x01c20cb8 0",
        "restart_write_present": False,
    }
    manifest["long_run_watchdog_disabled"] = True
    manifest["physical_executed"] = False

    script_item = next(item for item in manifest["files"]
                       if item["name"] == "native.guarded.scr")
    script_item["bytes"] = len(script)
    script_item["sha256"] = hashlib.sha256(script).hexdigest()
    script_item["source"] = str(Path(__file__).resolve())
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")

    unchanged = []
    changed = []
    for path in sorted(OUTPUT.iterdir()):
        source = SOURCE / path.name
        record = {"name": path.name, "bytes": path.stat().st_size,
                  "sha256": digest(path)}
        if source.is_file() and digest(source) == record["sha256"]:
            unchanged.append(record)
        else:
            changed.append(record)
    require([item["name"] for item in changed] ==
            ["manifest.json", "native.guarded.cmd", "native.guarded.scr"],
            "unexpected profile files changed")
    report = {
        "passed": True,
        "source_manifest_sha256": digest(SOURCE / 'manifest.json'),
        "source_script_sha256": digest(SOURCE / 'native.guarded.scr'),
        "watchdog_arming_removed": True,
        "watchdog_registers_cleared_before_booti": True,
        "timed_recovery_seconds": None,
        "unchanged_files": unchanged,
        "changed_files": changed,
    }
    (OUTPUT / "build-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
