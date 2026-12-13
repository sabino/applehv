"""Compose the reviewed 7E18 Stage 4 deltas from checked local parents."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_pinephone_uboot_bundle import legacy_script
parser = argparse.ArgumentParser(description=__doc__)
for name in ('base', 'reference', 'combined', 'input', 'display',
             'command-source', 'out'):
    parser.add_argument('--' + name, type=Path, required=True)
parser.add_argument('--touch-replay-accepted', action='store_true',
                    help='record the later reviewed unaligned-safe touch transport')
args = parser.parse_args()
BASE, REFERENCE, COMBINED, INPUT, DISPLAY, COMMAND_SOURCE, OUT = (
    getattr(args, name).resolve() for name in
    ('base', 'reference', 'combined', 'input', 'display', 'command_source', 'out'))
work_root = (ROOT / 'work').resolve()
if not all(path.is_relative_to(work_root) for path in
           (BASE, REFERENCE, COMBINED, INPUT, DISPLAY, COMMAND_SOURCE, OUT)):
    parser.error('all inputs and output must be beneath ignored work/')
if OUT.exists():
    parser.error('output directory already exists')


def sha(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    assert not OUT.exists()
    manifest = json.loads((BASE / "manifest.json").read_text())
    entries = {entry["name"]: entry for entry in manifest["files"]}
    assert {name: sha(BASE / name) for name in entries} == {
        name: entry["sha256"] for name, entry in entries.items()
    }
    assert sha(BASE / "kernel.bin") == sha(REFERENCE / "kernel.bin") == \
        "a76e5de5a61fad2b92a989d2c3cff2f92b0c2493bfb594a285a5098e28bef0fa"
    assert sha(BASE / "module.bin") == sha(REFERENCE / "module.bin") == \
        "f74c4ccf258e7c972adad430983f4a2f4c7517f8fe2645a000fa0255868f23c1"
    assert sha(BASE / "device-tree.bin") == sha(REFERENCE / "device-tree.bin") == \
        "834efeb4bad028a8aefbbba91443263288170702e529b5631f424c33aef72301"
    combined_report = json.loads((COMBINED / "build-report.json").read_text())
    assert {name: sha(COMBINED / name) for name in combined_report["files"]} == \
        combined_report["files"]
    input_report = json.loads((INPUT / "report.json").read_text())
    assert input_report["build"] == "7E18"
    assert input_report["profile"] == "phone"
    assert input_report["usb_input_source_ma"] == 900
    assert input_report["touch_delivery"]
    assert {"axp803_battery.c", "battery_native.c"} <= set(
        input_report["adapter_source_sha256"]
    )
    display_report = json.loads((DISPLAY / "build-report.json").read_text())
    assert display_report["files"]["kernel.bin"] == sha(DISPLAY / "kernel.bin")

    OUT.mkdir()
    for path in BASE.iterdir():
        if path.is_file():
            shutil.copyfile(path, OUT / path.name)
    for name in ("kernel.bin", "module.bin", "device-tree.bin"):
        shutil.copyfile(COMBINED / name, OUT / name)

    bootargs = bytearray((BASE / "bootargs.bin").read_bytes())
    assert struct.unpack_from("<I", bootargs, 0x10)[0] == 0x50840000
    assert struct.unpack_from("<I", bootargs, 0x30)[0] == 0xC07D4000
    assert struct.unpack_from("<I", bootargs, 0x34)[0] == (BASE / "device-tree.bin").stat().st_size
    struct.pack_into("<I", bootargs, 0x34, (OUT / "device-tree.bin").stat().st_size)
    (OUT / "bootargs.bin").write_bytes(bootargs)

    script = COMMAND_SOURCE.read_text()
    assert legacy_script(script) == (BASE / "native.guarded.scr").read_bytes()
    old_size = format((BASE / "device-tree.bin").stat().st_size, "x")
    new_size = format((OUT / "device-tree.bin").stat().st_size, "x")
    needle = (f'if test "${{filesize}}" != "{old_size}"; then '
              "echo size:device-tree.bin; exit 1; fi")
    assert script.count(needle) == 1
    script = script.replace(needle, needle.replace(old_size, new_size))
    assert script.count(new_size) == 1
    (OUT / "native.guarded.cmd").write_text(script)
    (OUT / "native.guarded.scr").write_bytes(legacy_script(script))

    changed = {"kernel.bin", "module.bin", "device-tree.bin", "bootargs.bin",
               "native.guarded.scr"}
    for name, entry in entries.items():
        entry["bytes"] = (OUT / name).stat().st_size
        entry["sha256"] = sha(OUT / name)
        if name in changed:
            entry["source"] = str((COMBINED / name).resolve()) if name in {
                "kernel.bin", "module.bin", "device-tree.bin"
            } else str(Path(__file__).resolve())
    manifest.update(
        profile="iphone313-stage4",
        physical_executed=False,
        selector_enabled=False,
        stage4_parent_manifest_sha256=sha(BASE / "manifest.json"),
        stage4_display_report_sha256=sha(DISPLAY / "build-report.json"),
        stage4_input_report_sha256=sha(INPUT / "report.json"),
        stage4_combined_report_sha256=sha(COMBINED / "build-report.json"),
        stage4_payload_slots={
            "watchdog": "0xc0801000..0xc0801308",
            "display": "0xc0802000..0xc0808000",
            "input": "0xc0809000..0xc0810000",
        },
        stage4_root_configuration="software renderer; physical region not changed by this profile build",
        stage4_language="English state is staged separately on the private 7E18 data volume",
        stage4_activation="local 7E18 state/runtime work pending after setup-screen hardware acceptance",
    )
    if args.touch_replay_accepted:
        manifest['stage4_touch_transport'] = (
            'unaligned-safe frame checksum byte stores; physical replay accepted')
    assert sha(OUT / "storage.bin") == "d5be988d4d0f79c4603c63762c4921d3e33d3c5ca85961f4195046ebb8dfbb2e"
    assert sha(OUT / "policy.bin") == "958be2883c97f71363b55121edb63f8b3ac71c373d74c2e6bcf63f8a4126f80c"
    for name in entries:
        if name not in changed:
            assert sha(OUT / name) == sha(BASE / name)
    (OUT / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    result = {
        "passed": True,
        "profile": str(OUT),
        "base_manifest_sha256": sha(BASE / "manifest.json"),
        "manifest_sha256": sha(OUT / "manifest.json"),
        "changed_files": sorted(changed),
        "preserved_files": sorted(set(entries) - changed),
        "files": {name: sha(OUT / name) for name in entries},
        "storage_preserved": True,
        "policy_preserved": True,
        "watchdog_payload_preserved": (OUT / "module.bin").read_bytes()[0x1000:0x1308] ==
            (BASE / "module.bin").read_bytes()[0x1000:0x1308],
        "root_or_data_written": False,
        "physical_executed": False,
    }
    assert result["watchdog_payload_preserved"]
    (OUT / "build-report.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
