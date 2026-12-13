#!/usr/bin/env python3
"""Prepare private inputs or assemble the three-profile PinePhone eMMC image offline."""
import argparse
import json
import os
from pathlib import Path
import plistlib
import shutil
import struct
import subprocess
import sys
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.hfs_volume import sha, Volume
from scripts import build_pinephone_hfs_card as hfs
from scripts import build_pinephone_standalone_image as disk
from scripts import prepare_public_boot_fat as fat
from scripts import prepare_public_hfs_tools as tools
from scripts.build_pinephone_emmc_boot import checked_input, recovery_command
from scripts.build_pinephone_visible_selector import router_command
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.prepare_public import PROFILES, DEFAULT_PROFILE

WORK = ROOT / 'work'
SETUP = WORK / 'public-setup'
GIB = 1024 ** 3
IMAGE_TOOLS = ('mkfs.fat', 'fsck.fat', 'mcopy', 'mmd')
SOFTWARE_SHA = 'cd86af7b7531c025ddb410f14481427415cdf54691616c9fa8f3f1cdce247636'
NAMES = {'3': 'iphone313', 'M': 'm68ap', 'N': 'n45ap'}
FILES = json.loads((ROOT / 'specs/daily-boot-files.json').read_text())['files']


def run(script, *args):
    subprocess.run([sys.executable, str(ROOT / 'scripts' / script), *args],
                   cwd=ROOT, check=True)


def private(path):
    path = path.absolute()
    if not path.is_relative_to(WORK) or path.resolve() != path or path.is_symlink():
        raise ValueError(f'Expected a private path under work/ without symlinks: {path}')
    return path


def software_root(source, target):
    """Replay the two recorded 7E18 HFS edits on a fresh private root copy."""
    if sha(source) != PROFILES[DEFAULT_PROFILE]['root_hfs_sha256']:
        raise ValueError('Unexpected stock 7E18 root')
    volume = Volume(source)
    try:
        item = volume.entries['System/Library/LaunchDaemons/com.apple.SpringBoard.plist']
        settings = plistlib.loads(volume.contents(item))
    finally:
        volume.close()
    settings['EnvironmentVariables'] = {
        'CA_ENABLE_MBX2D': '0', 'CA_ENABLE_OGL': '0', 'CA_AUTO_ENABLE_OGL': '0'}
    data = plistlib.dumps(settings, fmt=plistlib.FMT_XML, sort_keys=False)
    if len(data) != 1691 or item['_mode_physical_offset'] + 46 != 222369532:
        raise ValueError('Unexpected plist representation or location')
    with source.open('rb') as inp, target.open('xb') as out:
        shutil.copyfileobj(inp, out, 1024**2)
        out.seek(232226816)
        out.write(data)
        out.seek(222369532)
        out.write(struct.pack('>Q', len(data)))
    if sha(target) != SOFTWARE_SHA:
        raise ValueError('Software-rendered root differs from physical reference')


def seed(selected, archive):
    private(SETUP)
    for name in selected:
        if not (SETUP / name / 'extracted').exists():
            run('prepare_public.py', 'extract', '--profile', name)
        source = private(SETUP / name / 'extracted/root.hfs')
        if not source.is_file() or sha(source) != PROFILES[name]['root_hfs_sha256']:
            raise ValueError(f'Invalid extraction for {name}')
    run('prepare_public.py', 'sources')
    run('prepare_public.py', 'tools')
    folder = SETUP / 'tools/hfsprogs'
    if not folder.exists():
        tools.prepare(folder, archive)
    base = private(folder / tools.SOURCE_NAME)
    common = ['--formatter', base / 'newfs_hfs.tproj/newfs_hfs',
              '--fsck', base / 'fsck_hfs.tproj/fsck_hfs',
              '--hfsplus', SETUP / 'tools/xpwn-build/hfs/hfsplus']
    for name in selected:
        location = private(SETUP / name)
        source = location / 'extracted/root.hfs'
        out = private(location / 'seed')
        if out.exists():
            raise ValueError(f'Preserving existing seed at {out}. Use image or move it aside.')
        if name == DEFAULT_PROFILE:
            run('prepare_public_data_7e18.py', '--source', source, '--out', out, *common)
            software_root(source, out / 'root-software.hfsx')
        else:
            run('prepare_public_data_4a102.py', '--profile', name,
                '--root', source, '--out', out, *common)


def boot_tree(inputs, tree):
    """Copy only known files. Regenerate the router without a diagnostic trial."""
    tree.mkdir()
    for name, pin in FILES.items():
        src = private(inputs[name])
        target = tree / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(checked_input(src, pin))
    paths = {key: f'/profiles/{name}-emmc-daily-production1/native.guarded.scr'
             for key, name in NAMES.items()}
    scripts = {k: (tree / path[1:]).read_bytes() for k, path in paths.items()}
    recovery = {p.name: p.read_bytes() for p in (tree / 'jumpdrive').iterdir()}
    command = router_command(recovery_command(recovery),
                             (tree / 'selector/applehv-selector.itb').stat().st_size,
                             {k: len(v) for k, v in scripts.items()},
                             recovery_media='emmc', profile_payloads=scripts,
                             profile_paths=paths)
    router = legacy_script(command)
    if command_from_legacy(router) != command:
        raise ValueError('Router serialization failed')
    (tree / 'boot.scr').write_bytes(router)


def assemble(payloads, out, sectors):
    if sectors <= 8388608 + disk.GPT_ENTRY_SECTORS or sectors > 0xffffffff:
        raise ValueError('Capacity cannot fit the five partitions and backup GPT')
    private(out)
    for binary in IMAGE_TOOLS:
        if not shutil.which(binary):
            raise ValueError(f'Missing {binary}. Install dosfstools and mtools.')
    inputs = {}
    for name, profile in PROFILES.items():
        base = SETUP / name
        modern = name == DEFAULT_PROFILE
        root = private(base / ('seed/root-software.hfsx' if modern else 'extracted/root.hfs'))
        data = private(base / ('seed/data-ready.hfsx' if modern else 'seed/data.hfs'))
        if not root.is_file() or sha(root) != (SOFTWARE_SHA if modern else profile['root_hfs_sha256']):
            raise ValueError(f'Root differs for {name}')
        if not data.is_file() or data.stat().st_size != GIB // 2:
            raise ValueError(f'Missing 512 MiB data seed for {name}')
        report = json.loads(private(base / 'seed' / ('data-report.json' if modern else 'report.json')).read_text())
        if modern:
            if not report.get('passed') or report['data_sha256'] != sha(data):
                raise ValueError('Unverified 7E18 seed')
        elif report['profile'] != name or report['data_hfs_sha256'] != sha(data):
            raise ValueError(f'Unverified data seed for {name}')
        checker = private(SETUP / 'tools/hfsprogs' / tools.SOURCE_NAME / 'fsck_hfs.tproj/fsck_hfs')
        subprocess.run([checker, '-dfn', data], check=True)
        inputs[name] = root, data
    out.mkdir(parents=True, exist_ok=False)
    boot_tree(payloads, out / 'tree')
    fat.pack(out / 'tree', out / 'fat')
    reserved = uuid.UUID('8da63339-0007-60c0-c436-083ac8230908')
    volumes = []

    def add(path, name, start, size, guid, flags=0):
        if path.stat().st_size != size:
            raise ValueError(f'Wrong size for {name}')
        volumes.append(dict(path=path, role=name, first_lba=start, size_bytes=size,
                            sha256=sha(path), type_guid=guid, gpt_name=name, attributes=flags))

    root, data = inputs['ipod-1.1.4']
    add(root, 'N45 root', 2048, 293588992, hfs.APPLE_HFS_GUID)
    add(data, 'N45 data', 575488, GIB // 2, hfs.APPLE_HFS_GUID)
    add(out / 'fat/boot.fat', 'AHVBOOT', 1624064, GIB, disk.MICROSOFT_BASIC_DATA_GUID, 4)
    for name, start in [('iphone-1.1.4', 4194304), (DEFAULT_PROFILE, 6291456)]:
        root, data = inputs[name]
        result = hfs.build(root, out / name, data, GIB)
        if not result['passed']:
            raise ValueError(result['error'])
        if name == DEFAULT_PROFILE and result['data_first_lba'] != 849920:
            raise ValueError('Unexpected 7E18 data offset')
        add(Path(result['card']), name, start, GIB, reserved, 1 << 63)
    mbr, primary, entries, backup, layout = disk.make_gpt(sectors * 512, volumes)
    regions = [(0, mbr + primary + entries),
               (layout['backup_entries_lba'] * 512, entries + backup)]
    temp = out / 'emmc.partial'
    with temp.open('x+b') as stream:
        stream.truncate(sectors * 512)
        for offset, blob in regions:
            stream.seek(offset)
            stream.write(blob)
        for volume in volumes:
            stream.seek(volume['first_lba'] * 512)
            with volume['path'].open('rb') as source:
                if disk.copy_and_hash(source, stream, volume['size_bytes']) != volume['sha256']:
                    raise ValueError('Input changed during copy')
        stream.flush()
        os.fsync(stream.fileno())
        for offset, blob in regions:
            stream.seek(offset)
            if stream.read(len(blob)) != blob:
                raise ValueError('GPT readback mismatch')
        for placement, volume in zip(layout['partitions'], volumes, strict=True):
            digest = disk.hash_region(stream, placement['byte_offset'], placement['size_bytes'])
            if digest != volume['sha256']:
                raise ValueError('Partition readback mismatch')
            placement['sha256'] = digest
    layout.update(status='offline candidate', physical_install_verified=False,
                  device_written=False, bootloader_included=False, default_profile=DEFAULT_PROFILE)
    (out / 'layout.json').write_text(json.dumps(layout, indent=2) + '\n')
    temp.rename(out / 'emmc.img')
    print(f'Offline image and partition hashes in {out}. Fresh boot remains unverified.')


def main():
    os.umask(0o077)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['plan', 'seed', 'image'])
    parser.add_argument('--profile', choices=[*PROFILES, 'all'])
    location = parser.add_mutually_exclusive_group()
    location.add_argument('--parents', type=Path, help='Historical input directory under work/')
    location.add_argument('--boot-tree', type=Path, help='Local selector, jumpdrive and profiles tree under work/')
    parser.add_argument('--out', type=Path, default=WORK / 'emmc-candidate')
    parser.add_argument('--sectors', type=int, help='Exact eMMC user-area capacity in 512-byte sectors')
    parser.add_argument('--hfs-archive', type=Path)
    args = parser.parse_args()
    if not __debug__:
        parser.error('Python assertions must be enabled')
    if args.action == 'seed':
        if args.boot_tree or args.parents:
            parser.error('Boot input directories apply only to plan and image.')
        seed(PROFILES if args.profile == 'all' else [args.profile or DEFAULT_PROFILE], args.hfs_archive)
        return
    if args.profile and args.profile != 'all':
        parser.error('The daily selector requires all three profiles. Use --profile with seed.')
    parent = private(args.boot_tree or args.parents or WORK)
    payloads = {}
    missing = []
    for name, pin in FILES.items():
        relative = name if args.boot_tree else pin['source']
        path = private(parent / relative)
        payloads[name] = path
        if not path.is_file() or path.stat().st_size != pin['bytes'] or sha(path) != pin['sha256']:
            missing.append(relative)
    if args.action == 'plan':
        print(json.dumps(dict(default_profile=DEFAULT_PROFILE, profiles=list(PROFILES),
                              boot_files_required=len(FILES), missing_or_changed=missing,
                              assembly_tools_missing=[binary for binary in IMAGE_TOOLS
                                                      if not shutil.which(binary)],
                              recovery='Tow-Boot in boot0 and separate Jumpdrive recovery microSD',
                              warning='Writing an eMMC image can erase all existing phone data.',
                              physical_install_verified=False), indent=2))
    elif missing:
        parser.error('Run plan to see missing or changed local boot inputs.')
    elif not args.sectors:
        parser.error('Supply --sectors for the target capacity')
    else:
        assemble(payloads, args.out, args.sectors)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f'Preparation stopped: {exc}')
