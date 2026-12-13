"""Owned camera/input updates on the preserved clean persistent profile."""
from pathlib import Path
import hashlib,json,shutil
H=Path(__file__).resolve().parent;R=H.parents[1]
P=H/'profile15-upright-thumbnail';O=H/'profile16-native-halt'
old=H/'input7-home-power';new=H/'input8-native-halt';oldcam=H/'service9-upright-thumbnail';cam=H/'service10-rsb-restore'
def sha(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert sha(P/'manifest.json')=='ead7561f92faf6be2a860aa1d154c3595e57bcf29641dfd838bf2daf56d74dbb'
m=json.loads((P/'manifest.json').read_text())
for e in m['files']:assert sha(P/e['name'])==e['sha256']
for d in (old,new):
 r=json.loads((d/'report.json').read_text())
 assert sha(d/'kernel.bin')==r['kernel_output_sha256'] and sha(d/'timer.bin')==r['timer_output_sha256']
cr=json.loads((cam/'report.json').read_text());ocr=json.loads((oldcam/'report.json').read_text())
assert cr['passed'] and cr['kernel_jpeg_present'] and cr['apple_userland_words_modified']==0
assert cr['kernel_jpeg_report']==ocr['kernel_jpeg_report']
assert sha(cam/'camera.bin')==cr['sha256'] and cr['bytes']<=32768
assert not O.exists();shutil.copytree(P,O)
a=(old/'kernel.bin').read_bytes();b=(new/'kernel.bin').read_bytes();current=bytearray((P/'kernel.bin').read_bytes())
assert len(a)==len(b)==len(current);changes=[]
for i,(before,after) in enumerate(zip(a,b)):
 if before!=after:
  assert current[i]==before,(hex(i),current[i],before)
  current[i]=after;changes.append(i)
(O/'kernel.bin').write_bytes(current)
module=bytearray((P/'module.bin').read_bytes())
assert module[0x9000:]==(old/'timer.bin').read_bytes()[0x9000:]
module[0x9000:]=(new/'timer.bin').read_bytes()[0x9000:]
assert module[:0x9000]==(P/'module.bin').read_bytes()[:0x9000]
(O/'module.bin').write_bytes(module)
payload=bytearray((P/'aes.bin').read_bytes());before=(oldcam/'camera.bin').read_bytes();after=(cam/'camera.bin').read_bytes()
assert payload[0x8000:0x8000+len(before)]==before and not any(payload[0x8000+len(before):])
payload[0x8000:]=after+bytes(0x8000-len(after));(O/'aes.bin').write_bytes(payload)
assert payload[:0x8000]==(P/'aes.bin').read_bytes()[:0x8000]
for e in m['files']:
 if sha(O/e['name'])!=e['sha256']:e.update(sha256=sha(O/e['name']),source=str(Path(__file__).resolve()))
m.update(ready_to_boot=False,physical_executed=False,
 camera_service_report_sha256=sha(cam/'report.json'),camera_input_report_sha256=sha(new/'report.json'),
 camera_orientation_quarter_turns=2,camera_thumbnail_unused_layer_word_ignored=True,native_halt_enabled=True,native_halt_restart_other_ops_unchanged=True,camera_rsb_irq_serialized=True,camera_failed_restore_keeps_ownership=True,
 screenshot_chord='Home+Power',screenshot_shortcut='Volume Down',
 camera_native_preview='Owner-accepted upright stock H1ISP/CoreMedia/CoreAnimation; shared RSB cleanup corrected for halt',
 pending=['verified profile15 persistence recovery and fsck repair','full rollback hash recheck','shutdown candidate hardware acceptance'],
 camera_hardware_feedback_parent='Profile15: Camera and reboot photo persistence accepted; camera PMIC restore error -7 on RB_HALT')
assert m['long_run_watchdog_disabled'] and m['delayed_bsd_reboot_seconds'] is None
assert m['camera_userland_text_words']==0 and not m['camera_userland_text_modified'] and not m['signature_checks_modified']
assert m['physical_writes_enabled'] and m['camera_photo_persistence_enabled'] and not m['writes_volatile_only']
(O/'manifest.json').write_text(json.dumps(m,indent=2)+'\n')
changed=[p.name for p in O.iterdir() if sha(p)!=sha(P/p.name)]
assert sorted(changed)==['aes.bin','kernel.bin','manifest.json','module.bin'],changed
assert sha(O/'storage.bin')==sha(P/'storage.bin')
r=dict(passed=True,preparation_only=True,profile=str(O),manifest_sha256=sha(O/'manifest.json'),
 parent_manifest_sha256=sha(P/'manifest.json'),changed_files=sorted(changed),input_kernel_changed_bytes=len(changes),
 camera_bytes=cr['bytes'],camera_orientation_quarter_turns=2,screenshot_chord='Home+Power',
 kernel_jpeg_unchanged=True,activation_unchanged=True,storage_policy_unchanged=True,
 apple_userland_words_modified=0,signature_checks_modified=False,timed_watchdogs_disabled=True,
 hardware_executed=False,staging_performed=False)
with (H/'profile16-preparation.json').open('x') as f:json.dump(r,f,indent=2);f.write('\n')
print(json.dumps(r,indent=2))
