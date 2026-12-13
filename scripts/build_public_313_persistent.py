"""Switch the checked 7E18 clean Camera parent to bounded persistent data."""
from pathlib import Path
import argparse,hashlib,json,shutil,struct
R=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser(description=__doc__)
for name in ('parent','original-storage','persistent-storage','out'):
 parser.add_argument('--'+name,type=Path,required=True)
parser.add_argument('--parent-manifest-sha256',default='8ef859e86088340482860df130a9878f74db1887297e619264198295382acabe')
args=parser.parse_args()
P,original,persistent,O=(getattr(args,name).resolve() for name in
 ('parent','original_storage','persistent_storage','out'))
work_root=(R/'work').resolve()
if not all(path.is_relative_to(work_root) for path in (P,original,persistent,O)):
 parser.error('all inputs and output must be beneath ignored work/')
if O.exists(): parser.error('output directory already exists')
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
assert sha(P/'manifest.json')==args.parent_manifest_sha256
m=json.loads((P/'manifest.json').read_text())
for e in m['files']:assert sha(P/e['name'])==e['sha256']
assert m['camera_userland_text_words']==0 and not m['camera_userland_text_modified']
assert not m['signature_checks_modified'] and m['camera_kernel_jpeg_present']
assert m['long_run_watchdog_disabled'] and m['delayed_bsd_reboot_seconds'] is None
proof=json.loads((persistent/'report.json').read_text())
assert proof['passed'] and proof['preparation_only'] and not proof['physical_executed']
r=json.loads((original/'report.json').read_text())
for name,expected in r['source_sha256'].items():
 source=Path(name)
 if source.is_absolute():
  source=original/source.name if (original/source.name).is_file() else original.parent/source.name
 else: source=R/source
 assert sha(source)==expected,name
for name,expected in r['shared_source_sha256'].items():
 if name!='specs/guest/native-bindings.json':assert sha(R/name)==expected
assert sha(original/'storage.bin')==r['storage_sha256']
a=(original/'storage.raw').read_bytes();b=(persistent/'storage.raw').read_bytes()
pattern=struct.pack('<II',0x5a000000,0x02000000)
assert a.count(pattern)==1;at=a.index(pattern);assert at==0x3778
assert b==a[:at]+bytes(8)+a[at+8:]
live=(P/'storage.bin').read_bytes()
assert live[:0x12]==a[:0x12] and live[0x16:len(a)]==a[0x16:]
assert live[0x12:0x16]==bytes.fromhex('02f0b7fd')
assert live[at:at+8]==pattern and len(live)==65536
shutil.copytree(P,O)
(O/'storage.bin').write_bytes(live[:at]+bytes(8)+live[at+8:])
for e in m['files']:
 if e['name']=='storage.bin':e.update(sha256=sha(O/'storage.bin'),source=str(Path(__file__).resolve()))
m.update(profile='iphone313-stock-h1isp-kernel-jpeg-camera-persistent-trial',
 camera_photo_persistence_enabled=True,physical_writes_enabled=True,
 writes_volatile_only=False,guest_writes_volatile_only=False,cow_physical=None,cow_bytes=0,
 storage_policy='Physical writes only inside private 7E18 data sectors 7141376..8189951; root, GPT, M68/N45 and other media reject writes',
 ready_to_boot=False,physical_executed=False,pending=['fresh protected-region and full 7E18 fsck receipts','full rollback hash recheck'],
 camera_persistence_authorization='Preparation only; physical data writes require the local owner to review and authorize the candidate')
(O/'manifest.json').write_text(json.dumps(m,indent=2)+'\n')
changed=[n for n in sorted(x.name for x in P.iterdir()) if sha(P/n)!=sha(O/n)]
assert changed==['manifest.json','storage.bin']
assert (P/'storage.bin').read_bytes()[:at]==(O/'storage.bin').read_bytes()[:at]
assert (P/'storage.bin').read_bytes()[at+8:]==(O/'storage.bin').read_bytes()[at+8:]
report={'passed':True,'preparation_only':True,'physical_executed':False,'parent_manifest_sha256':sha(P/'manifest.json'),
 'manifest_sha256':sha(O/'manifest.json'),'changed_files':changed,'field_offset':hex(at),'changed_field_span':8,
 'changed_bytes':sum(x!=y for x,y in zip(live,(O/'storage.bin').read_bytes())),
 'camera_activation_input_kernel_unchanged':True,'apple_userland_words_modified':0,'signing_checks_modified':False,
 'physical_writable_first_sector':7141376,'physical_writable_last_sector':8189951,'timed_watchdogs_disabled':True,
 'clean_boot_ready':False}
(O/'preparation.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
