from pathlib import Path
import hashlib,json,shutil,struct
H=Path(__file__).resolve().parent;R=H.parents[1]
B=R/'work/continue-7e18-stage4-20261003-001/physical-stage4-owner1/replay-diagnostic1/runtime-final1/qemu-profile'
old=R/'work/iphone313-qemu-20261002-001/stage4-input-power1/input-qemu12'
new=H/'input6-clean';cam=H/'service8-clean';launch=H/'kernel-jpeg3'
O=R/'work/iphone313-qemu-20261002-001/camera-qemu12-clean/profile'
def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
report=json.loads((B/'build-report.json').read_text())
assert report['files']=={n:sha(B/n) for n in report['files']}
assert report['files']['kernel.bin']=='2a3a17d0931f4fca538f7a8ca7ca34bf65c6164111655ed23d8a93159bb7226d'
for p in [old,new]:
 r=json.loads((p/'report.json').read_text());assert sha(p/'kernel.bin')==r['kernel_output_sha256']
 assert sha(p/'timer.bin')==r['timer_output_sha256']
assert not O.exists();shutil.copytree(B,O)
original=(old/'kernel.bin').read_bytes();replacement=(new/'kernel.bin').read_bytes()
kernel=bytearray((O/'kernel.bin').read_bytes());assert len(original)==len(replacement)==len(kernel)
changed=[]
for i,(a,b) in enumerate(zip(original,replacement)):
 if a!=b:
  assert kernel[i]==a,(hex(i),kernel[i],a)
  kernel[i]=b;changed.append(i)
module=bytearray((O/'module.bin').read_bytes());assert module[0x9000:]==(old/'timer.bin').read_bytes()[0x9000:]
module[0x9000:]=(new/'timer.bin').read_bytes()[0x9000:];(O/'module.bin').write_bytes(module)
for folder,name,offset in [(cam,'aes.bin',0x8000),(launch,'storage.bin',0x8000)]:
 source_name='camera.bin' if folder==cam else 'jpeg.bin'
 r=json.loads((folder/'report.json').read_text());assert r['passed'] and sha(folder/source_name)==r['sha256']
 raw=bytearray((O/name).read_bytes());assert not any(raw[offset:])
 code=(folder/source_name).read_bytes();assert offset+len(code)<=len(raw)
 raw[offset:offset+len(code)]=code;(O/name).write_bytes(raw)
(O/'kernel.bin').write_bytes(kernel)
report.update(parent=str(B),input_report_sha256=sha(new/'report.json'),camera_report_sha256=sha(cam/'report.json'),
 kernel_jpeg_report_sha256=sha(launch/'report.json'),camera_userland_text_words=0,signature_checks_modified=False,input_kernel_changed_bytes=len(changed),
 scope='Clean stock-userland kernel JPEG service publication only; OV5640/CSI/Goodix unmodeled',physical_executed=False,
 files={n:sha(O/n) for n in report['files']})
(O/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
assert json.loads((B/'build-report.json').read_text())['files']=={n:sha(B/n) for n in report['files']}
print('QEMU guarded merge',len(changed),'input bytes; physical baseline untouched')
