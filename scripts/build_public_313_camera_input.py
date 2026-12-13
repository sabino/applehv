"""Build an exact 7E18 Camera input delta using checked local parents."""

import argparse
import hashlib
import json
from argparse import Namespace
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_pinephone_xnu_native_buttons import build


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mode', choices=('clean', 'home-power', 'native-halt'), required=True)
    for name in ('stock-kernel', 'base', 'camera', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--poweroff-parent', type=Path)
    args = parser.parse_args()
    stock, base, camera, out = (getattr(args, name).resolve() for name in
                                ('stock_kernel', 'base', 'camera', 'out'))
    parent = args.poweroff_parent.resolve() if args.poweroff_parent else None
    work_root = (ROOT / 'work').resolve()
    paths = (stock, base, camera, out) + ((parent,) if parent else ())
    if not all(path.is_relative_to(work_root) for path in paths):
        parser.error('all inputs and output must be beneath ignored work/')
    if out.exists():
        parser.error('output directory already exists')
    if (args.mode == 'native-halt') != (parent is not None):
        parser.error('--poweroff-parent is required only for native-halt')
    camera_report = json.loads((camera / 'report.json').read_text())
    if (not camera_report['passed'] or not camera_report['kernel_jpeg_present'] or
            camera_report['apple_userland_words_modified'] != 0 or
            not camera_report.get('entry') or not camera_report.get('shutdown_entry')):
        parser.error('Camera parent report does not satisfy exact input build')
    base_report = json.loads((base / 'build-report.json').read_text())
    for name in ('kernel.bin', 'module.bin'):
        if digest(base / name) != base_report['files'][name]:
            parser.error('base file hash mismatch: ' + name)
    if parent:
        manifest = json.loads((parent / 'manifest.json').read_text())
        for item in manifest['files']:
            if digest(parent / item['name']) != item['sha256']:
                parser.error('poweroff parent file hash mismatch: ' + item['name'])
    build_args = dict(
        build='7E18', stock_kernel=stock, timer=base / 'module.bin',
        kernel=base / 'kernel.bin', out=out, profile='phone',
        native_battery=True, usb_input_source_ma=900, camera_gate0=True,
        camera_probe_va=int(camera_report['entry'], 16),
        camera_shutdown_va=int(camera_report['shutdown_entry'], 16),
        auto_wake_probe=False, battery_power_probe=False, touch_gate0=True,
        touch_responder=True, touch_delivery=True, touch_selftest=False,
        watchdog_recovery=False, watchdog_test_panic=False,
        watchdog_test_shutdown_stall=False)
    if parent:
        build_args.update(native_poweroff=True,
                          poweroff_storage=parent / 'storage.bin',
                          poweroff_policy=parent / 'policy.bin')
    result = build(Namespace(**build_args))
    print(json.dumps({key: result[key] for key in
                      ('build', 'module_bytes', 'camera_gate0',
                       'camera_shutdown_va', 'kernel_output_sha256',
                       'timer_output_sha256')}, indent=2))


if __name__ == '__main__':
    main()
