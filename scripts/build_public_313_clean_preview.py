"""Compose the 7E18 clean Camera preview parent from checked local builds."""
from pathlib import Path
import argparse,hashlib,json,shutil,struct
R=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser(description=__doc__)
for name in ('parent','old-input','new-input','camera','jpeg','out'):
 parser.add_argument('--'+name,type=Path,required=True)
parser.add_argument('--parent-manifest-sha256',default='de4556a28460166e7d3d8e30fd58cc903f09d8e696927912926ee196aef5f173')
args=parser.parse_args()
P,old,new,cam,jpeg,O=(getattr(args,name).resolve() for name in
 ('parent','old_input','new_input','camera','jpeg','out'))
work_root=(R/'work').resolve()
if not all(path.is_relative_to(work_root) for path in (P,old,new,cam,jpeg,O)):
 parser.error('all inputs and output must be beneath ignored work/')
if O.exists(): parser.error('output directory already exists')
def sha(p):return hashlib.file_digest(p.open('rb'),'sha256').hexdigest()
assert sha(P/'manifest.json')==args.parent_manifest_sha256
parent_manifest=json.loads((P/'manifest.json').read_text())
for item in parent_manifest['files']:
 assert sha(P/item['name'])==item['sha256'],item['name']
for d in (old,new):
 r=json.loads((d/'report.json').read_text())
 assert sha(d/'kernel.bin')==r['kernel_output_sha256']
 assert sha(d/'timer.bin')==r['timer_output_sha256']
cr=json.loads((cam/'report.json').read_text());jr=json.loads((jpeg/'report.json').read_text())
assert cr['passed'] and cr['kernel_jpeg_present'] and sha(cam/'camera.bin')==cr['sha256']
assert jr['passed'] and jr['apple_userland_words_modified']==0 and jr['signature_checks_modified'] is False
assert cr['kernel_jpeg_report']==jr and sha(jpeg/'jpeg.bin')==jr['sha256']
shutil.copytree(P,O)
a=(old/'kernel.bin').read_bytes();b=(new/'kernel.bin').read_bytes()
current=bytearray((O/'kernel.bin').read_bytes());changes=[]
assert len(a)==len(b)==len(current)
for i,(before,after) in enumerate(zip(a,b)):
 if before!=after:
  assert current[i]==before,(hex(i),current[i],before)
  current[i]=after;changes.append(i)
(O/'kernel.bin').write_bytes(current)
m=bytearray((O/'module.bin').read_bytes())
assert m[0x9000:]==(old/'timer.bin').read_bytes()[0x9000:]
m[0x9000:]=(new/'timer.bin').read_bytes()[0x9000:];(O/'module.bin').write_bytes(m)
for name,directory,filename in (('aes.bin',cam,'camera.bin'),('storage.bin',jpeg,'jpeg.bin')):
 payload=bytearray((O/name).read_bytes());assert not any(payload[0x8000:])
 code=(directory/filename).read_bytes();assert 0<len(code)<=0x8000
 payload[0x8000:0x8000+len(code)]=code;(O/name).write_bytes(payload)
launch=json.loads((R/'specs/guest/7e18-camera-launch.json').read_text())
for hook in launch['hooks'].values():
 off=int(hook['address'],16)-0xc0000000
 assert struct.unpack_from('<I',current,off)[0]==int(hook['original'],16)
manifest=json.loads((O/'manifest.json').read_text());entries={x['name']:x for x in manifest['files']}
assert manifest['long_run_watchdog_disabled'] and manifest['delayed_bsd_reboot_seconds'] is None
assert manifest['physical_writes_enabled'] is False and manifest['writes_volatile_only']
for name in ('kernel.bin','module.bin','aes.bin','storage.bin'):
 entries[name]['sha256']=sha(O/name);entries[name]['source']=str(Path(__file__).resolve())
manifest.update(profile='iphone313-stock-h1isp-kernel-jpeg-camera-trial',ready_to_boot=True,
 camera_service_report_sha256=sha(cam/'report.json'),camera_input_report_sha256=sha(new/'report.json'),
 camera_slot='0xc0828000..0xc0830000',camera_kernel_jpeg_slot='0xc0818000..0xc0820000',
 camera_kernel_jpeg_report_sha256=sha(jpeg/'report.json'),
 camera_backend='shared OV5640/CSI/four-buffer DMA/orientation/exposure',
 camera_native_preview='stock Celestial/FigRecorder/H1ISP/CoreMedia/IOSurface; physical acceptance pending',
 camera_jpeg_adapter_present=False,camera_kernel_jpeg_present=True,camera_buffer_pool=6,
 camera_preview_format='YUYV400x304-video-range',camera_still_format='YUYV1600x1200-resampled-from-VGA',
 camera_jpeg_result='kernel-encoded compressed IOSurface and byte length',camera_target_process='stock mediaserverd',
 camera_photo_persistence_enabled=False,camera_userland_text_words=0,camera_text_patch_diagnostic=False,
 camera_userland_text_modified=False,signature_checks_modified=False,
 physical_executed=False,root_or_data_changed=False)
(O/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
report=dict(passed=True,profile=str(O),manifest_sha256=sha(O/'manifest.json'),
 parent_manifest_sha256=sha(P/'manifest.json'),
 changed_files=[p.name for p in O.iterdir() if sha(p)!=sha(P/p.name)],
 input_kernel_changed_bytes=len(changes),camera_bytes=cr['bytes'],kernel_jpeg_bytes=jr['bytes'],
 camera_userland_text_words=0,camera_syscall_installer_hooks_present=False,
 signature_checks_modified=False,physical_executed=False,
 timed_watchdogs_disabled=True,root_or_data_changed=False,m68_or_n45_modified=False)
(O/'preparation.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
