"""Battery-only candidate, accepted allocator layout, and constant-only volatile data."""
from pathlib import Path
import json,hashlib,struct,shutil,sys
R=Path.cwd();H=R/'work/queued-candidates-20261006-001';N=R/'work/restart-el2-20261005-001/normal2';B=N/'profile';P=H/'battery-base1';P.mkdir();sys.path.insert(0,str(R));sha=lambda b:hashlib.sha256(b).hexdigest()
m=json.loads((B/'manifest.json').read_text())
for e in m['files']:
 b=(B/e['name']).read_bytes();assert sha(b)==e['sha256']
 if e['name'] not in ('native.guarded.cmd','native.guarded.scr'): (P/e['name']).write_bytes(b)
old=(N/'input/kernel.bin').read_bytes();new=(H/'battery-input-alone1/kernel.bin').read_bytes();k=bytearray((N/'kernel-ram.bin').read_bytes());diff=[]
for i,(x,y) in enumerate(zip(old,new)):
 if x!=y:assert k[i]==x;diff.append(i);k[i]=y
(P/'kernel.bin').write_bytes(k)
a=bytearray((B/'initializer.bin').read_bytes())
for w in m['initializer_ram_word_checks']:
 at=w['physical_address']-0x40080000;assert struct.unpack_from('<I',a,at)[0]==w['before'];struct.pack_into('<I',a,at,w['after'])
assert sha(a)==m['initializer_ram_sha256'];(P/'initializer.bin').write_bytes(a)
t=bytearray((B/'module.bin').read_bytes());newt=(H/'battery-input-alone1/timer.bin').read_bytes();assert len(t)==len(newt)==65536;t[0x9000:]=newt[0x9000:];(P/'module.bin').write_bytes(t)
s=bytearray((B/'storage.bin').read_bytes());assert sha(s)=='9a4dab499e6a041bacfb634564eab61e995425e091d935c62ef1f77436ef55f2';assert s[0x3778:0x3780]==bytes(8)
struct.pack_into('<II',s,0x3778,0x5a000000,0x02000000);(P/'storage.bin').write_bytes(s)
# Existing mapping filter admits this exact private COW range; all code and JPEG tail stay identical.
assert s[:0x3778]==(B/'storage.bin').read_bytes()[:0x3778] and s[0x3780:]==(B/'storage.bin').read_bytes()[0x3780:]
m.update(profile='iphone313-battery-alone-base1',explicit_trial=True,physical_writes_enabled=False,writes_volatile_only=True,volatile_data_bytes=33554432,battery_only=True,allocator_frontier='0x50840000',native_driver_regions_enlarged=False,kernel_ram_sha256=sha(k),initializer_ram_sha256=sha(a),input_bytes=json.loads((H/'battery-input-alone1/report.json').read_text())['module_bytes'],cow_binding_offset='0x3778',storage_jpeg_code_unchanged=True,input_kernel_changed_bytes=len(diff),boot_watchdog_seconds=16,runtime_cutoff_seconds=None)
m['files']=[dict(name=p.name,bytes=p.stat().st_size,sha256=sha(p.read_bytes())) for p in sorted(P.iterdir())];(P/'manifest.json').write_text(json.dumps(m,indent=2)+'\n');print('Battery-alone base',m['input_bytes'],m['allocator_frontier'],sha(k),sha(s))
