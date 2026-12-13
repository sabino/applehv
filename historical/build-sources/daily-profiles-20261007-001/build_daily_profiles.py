"""Compose guarded daily boot files offline; never stage or access a device."""
from pathlib import Path
import hashlib, json, re, subprocess, sys, zlib

R = Path(__file__).resolve().parents[2]
D = Path(__file__).resolve().parent
E = R / 'work/emmc-boot-20261006-001'
sys.path.insert(0, str(R))
from applehv.uboot_guard import crc32_guard, guarded_boot, pinephone_production_handoff
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script

def sha(p):
    with Path(p).open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

def verify_files(path, expected_manifest):
    assert sha(path / 'manifest.json') == expected_manifest
    manifest = json.loads((path / 'manifest.json').read_text())
    for e in manifest['files']:
        assert Path(e['name']).name == e['name']
        assert (path / e['name']).stat().st_size == e['bytes']
        assert sha(path / e['name']) == e['sha256'], str(path / e['name'])
    return manifest

results = {}
camera_parent = E / 'iphone313-emmc-camera-adopt1'
verify_files(camera_parent, '10ece42c9ef5f6bb574f9f1c55f0e50f93628691b3845137b769b287a0058752')
camera_report = json.loads((E / 'camera-adopt1/report.json').read_text())
input_report = json.loads((E / 'input-camera-adopt1/report.json').read_text())
assert sha(E / 'camera-adopt1/report.json') == '4f0be5243a221cafe79e9a003f80bffeb2e90996b8e87592142bf78c9292c0f5'
assert sha(E / 'input-camera-adopt1/report.json') == 'f917514f7bd1fee50c15c6ac98657175ec803ee95f0373e2359e2c4b08122f9e'
assert camera_report['passed'] and input_report['entry_addresses_unchanged']
assert camera_report['sha256'] == sha(camera_parent / 'camera.bin')
assert input_report['input_sha256'] == sha(camera_parent / 'input.bin')
m68 = D / 'm68-camera-adopt3'
mr = json.loads((m68 / 'report.json').read_text())
assert mr['passed'] and mr['synthetic_loader_preservation_test_passed']
assert sha(m68 / 'audio.bin') == mr['audio_sha256']
assert sha(m68 / 'timer.bin') == mr['timer_sha256']

profiles = [
    ('iphone313-daily3', E / 'iphone313-emmc-production2',
     'e59bc0ce9a4674c6a8ef1af0cdd66cb31001af3f69c3c609360ed7c2eb272ab8',
     {'camera.bin': camera_parent / 'camera.bin', 'input.bin': camera_parent / 'input.bin'}),
    ('m68ap-daily3', E / 'm68ap-emmc-production1',
     '52508140dfae564157a1227dd0812bbb0c711dceefeb8536774428d56d6eb658',
     {'audio.bin': m68 / 'audio.bin', 'timer.bin': m68 / 'timer.bin'}),
    ('n45ap-daily3', E / 'n45ap-emmc-production1',
     '8f4174f13b6e1759bc1104d6e3128a0b250fd6725b243204a2eaec0863a9333d', {}),
]
for name, parent, expected, replacements in profiles:
    out = D / name; assert not out.exists()
    manifest = verify_files(parent, expected)
    assert manifest['normal_profile'] and not manifest['explicit_trial']
    assert manifest['physical_writes_enabled']
    out.mkdir()
    for e in manifest['files']:
        if e['name'] not in ('native.guarded.cmd', 'native.guarded.scr'):
            src = replacements.get(e['name'], parent / e['name'])
            subprocess.run(['cp', '--reflink=always', str(src), str(out / e['name'])], check=True)
    command = command_from_legacy((parent / 'native.guarded.scr').read_bytes())
    if (parent / 'native.guarded.cmd').exists():
        assert command == (parent / 'native.guarded.cmd').read_text()
    header, boundary, _ = command.partition('setenv ahv_boot_guard 1\n')
    assert boundary
    steps = re.findall(r'^  if (.*); then$', command, re.M)
    assert len(steps) > 35
    old_directory = '/profiles/' + parent.name + '/'
    new_directory = '/profiles/' + name + '/'
    for entry in manifest['loaders']:
        file = entry['name']; address = entry['address']
        address = int(address, 16) if isinstance(address, str) else address
        assert entry['path'].startswith(old_directory)
        needles = [f'fatload {source} {address:#x} {entry["path"]}' for source in
                   ('mmc 1:3', '${devtype} ${devnum}:${distro_bootpart}')]
        matched = [needle for needle in needles if needle in steps]
        assert len(matched) == 1
        needle = matched[0]; assert steps.count(needle) == 1
        i = steps.index(needle)
        assert steps[i + 1] == f'test "${{filesize}}" = "{entry["bytes"]:x}"'
        before = (parent / file).read_bytes()
        assert steps[i + 2] == crc32_guard(address, before)
        data = (out / file).read_bytes()
        steps[i:i + 3] = [needle.replace(old_directory, new_directory),
            f'test "${{filesize}}" = "{len(data):x}"', crc32_guard(address, data)]
        entry.update(path=entry['path'].replace(old_directory, new_directory), bytes=len(data))
        for field in ('sha256', 'loaded_sha256', 'ram_sha256'):
            if field in entry:
                entry[field] = sha(out / file)
        if 'crc32' in entry:
            entry['crc32'] = zlib.crc32(data) & 0xffffffff
    steps = [step.replace(old_directory, new_directory) for step in steps]
    assert all(x in steps for x in pinephone_production_handoff())
    assert not any('mw.l 0x01c20cb4 1' in x or 'mw.l 0x01c20cb8 0xb1' in x for x in steps)
    command = header + guarded_boot(steps)
    (out / 'native.guarded.cmd').write_text(command)
    (out / 'native.guarded.scr').write_bytes(legacy_script(command))
    assert command_from_legacy((out / 'native.guarded.scr').read_bytes()) == command
    manifest.update(profile=name, profile_directory='profiles/' + name,
        status='offline-prepared-not-staged', normal_profile=True, explicit_trial=False,
        production_parent_manifest_sha256=expected, boot_runtime_watchdog=False,
        runtime_watchdog=False, runtime_cutoff_seconds=None, final_drained_reset_fallback_preserved=True,
        auto_camera_replay=False, selector_enabled=False, physical_executed=False,
        hardware_executed=False, apple_userland_words_modified=0,
        device_access=False, old_primary_profiles_modified=False,
        script_bytes=(out / 'native.guarded.scr').stat().st_size,
        script_sha256=sha(out / 'native.guarded.scr'),
        build_script={'path':str(Path(__file__).relative_to(R)), 'sha256':sha(__file__)},
        pending=['Root-managed protected staging and automatic COW boot/recovery',
                 'Owner daily menu UI/battery/manual Camera/Power-slider checks',
                 'Production watchdog-off and ordinary restart acceptance',
                 'Persistent-photo regression in accepted writable 7E18 private data'])
    if name.startswith('iphone313'):
        manifest.update(camera_service_report_sha256=sha(E / 'camera-adopt1/report.json'),
            camera_input_report_sha256=sha(E / 'input-camera-adopt1/report.json'),
            camera_verified_analog_adoption=True, camera_digital_off_guard_preserved=True,
            camera_cleanup_error_separated=True, camera_power_diagnostic=False,
            kernel_unchanged_from_accepted_production=True,
            initializer_unchanged_from_watchdog_off_production=True)
        assert sha(out / 'kernel.bin') == sha(parent / 'kernel.bin')
        assert sha(out / 'initializer.bin') == sha(parent / 'initializer.bin')
        assert manifest['allocator_frontier'] == '0x50900000'
    elif name.startswith('m68ap'):
        manifest.update(camera_verified_analog_adoption=True, camera_digital_off_guard_preserved=True,
            camera_adoption_report_sha256=sha(m68 / 'report.json'),
            camera_manual_module_sha256=mr['module_sha256'], camera_cleanup_error_separated=True,
            kernel_unchanged_from_accepted_production=True)
        assert sha(out / 'kernel.bin') == sha(parent / 'kernel.bin')
    manifest['files'] = [{'name':p.name,'bytes':p.stat().st_size,'sha256':sha(p)} for p in sorted(out.iterdir())]
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    for entry in manifest['files']:
        assert sha(out / entry['name']) == entry['sha256']
    assert sha(parent / 'manifest.json') == expected
    results[name] = dict(passed=True, path=str(out.relative_to(R)), profile_directory=manifest['profile_directory'],
        manifest_sha256=sha(out / 'manifest.json'), script_sha256=sha(out / 'native.guarded.scr'),
        kernel_sha256=sha(out / 'kernel.bin'), timer_sha256=sha(out / 'timer.bin') if (out / 'timer.bin').exists() else None,
        module_sha256=sha(out / 'module.bin') if (out / 'module.bin').exists() else None,
        changed_payloads=list(replacements), boot_runtime_watchdog=False,
        final_drained_reset_fallback_preserved=True, device_access=False, physical_executed=False)
(D / 'daily-build-report.json').write_text(json.dumps(results, indent=2) + '\n')
print(json.dumps(results, indent=2))
