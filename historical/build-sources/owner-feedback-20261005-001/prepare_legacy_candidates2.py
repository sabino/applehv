"""Compose already-tested candidates and validate staging against RO readback.

No device access, staging, boot-profile promotion or volume changes.
"""
from pathlib import Path
import hashlib
import json
import re
import shutil
import struct
import sys

H = Path(__file__).resolve().parent
R = H.parents[1]
sys.path.insert(0, str(R))
from scripts.stage_pinephone_native_bundle import validate


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write(path, value):
    Path(path).write_text(json.dumps(value, indent=2) + '\n')


readback = json.loads((H / 'live-profile-readback.json').read_text())
assert readback['passed'] and readback['read_only_mount']
for record in readback['files']:
    assert sha(H / 'live-boot-files' / record['path']) == record['sha256']

manual = H / 'camera-manual-fresh2/profile'
out = H / 'm68-manual-halt-profile2'
out.mkdir(exist_ok=False)
manifest = json.loads((manual / 'manifest.json').read_text())
for record in manifest['files']:
    assert sha(manual / record['name']) == record['sha256']
    shutil.copyfile(manual / record['name'], out / record['name'])
for name in ('kernel.bin', 'timer.bin'):
    shutil.copyfile(H / 'm68-halt4' / name, out / name)
halt = json.loads((H / 'm68-halt4/report.json').read_text())
manifest.update(profile='m68ap-manual-camera-final-halt-candidate',
                status='built_and_qemu_route_checked_not_installed',
                source_manifest_sha256=sha(manual / 'manifest.json'),
                final_halt_report_sha256=sha(H / 'm68-halt4/report.json'),
                final_halt_payload_sha256=halt['payload_sha256'],
                stock_bsd_shutdown_required=True,
                authoritative_storage_drain_required=True,
                physical_poweroff_accepted=False,
                physical_executed=False, staged=False)
manifest['files'] = [dict(name=p.name, bytes=p.stat().st_size, sha256=sha(p))
                     for p in sorted(out.iterdir())]
write(out / 'manifest.json', manifest)

staging = []
for profile, directory, candidate, names in (
    ('m68ap', 'profiles/m68ap', out,
     ('kernel.bin', 'timer.bin', 'audio.bin', 'native.guarded.scr', 'manifest.json')),
    ('n45ap', 'native', H / 'n45-halt2', ('kernel.bin', 'timer.bin')),
):
    live = H / 'live-boot-files' / directory
    kernel = (candidate / 'kernel.bin').read_bytes()
    stage = dict(profile_directory=directory,
                 rollback_name='rollback-owner-feedback-candidate1',
                 kernel_word_checks=[dict(offset='0x14b8b0',
                                         value=hex(struct.unpack_from('<I', kernel, 0x14b8b0)[0]))],
                 files=[dict(name=name, candidate_path=str(candidate / name),
                             candidate_sha256=sha(candidate / name),
                             expected_current_sha256=sha(live / name)) for name in names])
    if profile == 'm68ap':
        stage['kernel_word_checks'].append(dict(offset='0xfd58c', value=hex(struct.unpack_from('<I', kernel, 0xfd58c)[0])))
    validate(stage, H / 'live-boot-files')
    write(H / (profile + '-staging-preview2.json'), stage)
    staging.append(dict(profile=profile, passed=True, file_count=len(names),
                        manifest_sha256=sha(H / (profile + '-staging-preview2.json')),
                        live_snapshot_verified=True, device_accessed=False))

# Preserve the original QEMU result; separately qualify the PMIC model limit.
uart = (H / 'legacy-halt-qemu1/uart0.txt').read_bytes()
match = re.search(rb'AppleHV 4A102 halt: error=(-?\d+) drained=(\d+) requested=(\d+)', uart)
assert match
halt_state = dict(zip(('error', 'drained', 'requested'), map(int, match.groups())))
write(H / 'legacy-halt-qemu-route-limit2.json', dict(
    stock_halt_and_native_drain_observed=True, native_result=halt_state,
    pmic_poweroff_request_observed=bool(halt_state['requested']),
    physical_poweroff_proven=False,
    limit='QEMU reaches the original final-halt adapter after stock shutdown; its PMIC transaction fails readback. ARM fixtures separately cover a real successful callback contract.'))

write(H / 'legacy-candidates-ready2.json', dict(
    passed=True, physical_executed=False, staged=False,
    m68_profile_manifest_sha256=sha(out / 'manifest.json'),
    staging_previews=staging,
    m68_kernel_sha256=sha(out / 'kernel.bin'),
    m68_timer_sha256=sha(out / 'timer.bin'),
    m68_audio_sha256=sha(out / 'audio.bin'),
    protected_volumes_written=False, cpu_clock_changed=False))
print(json.dumps(staging, indent=2))
