"""Keep the accepted COW/early-watchdog trial; replace only original camera code."""
from pathlib import Path
import hashlib,json,re,subprocess,sys
R=Path.cwd();D=R/'work/emmc-boot-20261006-001';B=R/'work/queued-candidates-20261006-001/ram-delta1';P=D/'iphone313-emmc-camera-adopt1';assert not P.exists();sys.path.insert(0,str(R))
from applehv.uboot_guard import crc32_guard,guarded_boot
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_jumpdrive_native_selector import command_from_legacy
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
m=json.loads((B/'manifest.json').read_text());assert m['explicit_trial'] and not m['physical_writes_enabled'] and m['boot_watchdog_seconds']==16 and m['runtime_cutoff_seconds'] is None
ir=json.loads((D/'input-camera-adopt1/report.json').read_text());cr=json.loads((D/'camera-adopt1/report.json').read_text());assert ir['passed'] and cr['passed'] and not cr['apple_userland_words_modified']
P.mkdir()
for e in m['files']:
 assert sha(B/e['name'])==e['sha256']
 if e['name'] not in ('native.guarded.cmd','native.guarded.scr'):
  src=D/'camera-adopt1/camera.bin' if e['name']=='camera.bin' else D/'input-camera-adopt1/input.bin' if e['name']=='input.bin' else B/e['name'];subprocess.run(['cp','--reflink=always',str(src),str(P/e['name'])],check=True)
old='/profiles/iphone313-ram-cow1/';new='/profiles/'+P.name+'/'
cmd=command_from_legacy((B/'native.guarded.scr').read_bytes());steps=re.findall(r'^  if (.*); then$',cmd,re.M);assert len(steps)>50
for e in m['loaders']:
 if e['name'] in ('input.bin','camera.bin'):
  name=e['name'];address=e['address'];at=steps.index(f'fatload mmc 1:3 {address:#x} {e["path"]}');assert steps[at+1]==f'test "${{filesize}}" = "{e["bytes"]:x}"';assert steps[at+2]==crc32_guard(address,(B/name).read_bytes())
  data=(P/name).read_bytes();steps[at+1:at+3]=[f'test "${{filesize}}" = "{len(data):x}"',crc32_guard(address,data)];e.update(bytes=len(data),loaded_sha256=sha(P/name),ram_sha256=sha(P/name))
 if e['path'].startswith(old):e['path']=e['path'].replace(old,new)
steps=[x.replace(old,new) for x in steps];cmd=guarded_boot(steps);(P/'native.guarded.cmd').write_text(cmd);(P/'native.guarded.scr').write_bytes(legacy_script(cmd));assert command_from_legacy((P/'native.guarded.scr').read_bytes())==cmd
m.update(profile=P.name,profile_directory='profiles/'+P.name,normal_profile=False,runtime_watchdog=True,production_changed=False,physical_executed=False,camera_cleanup_error_separated=True,camera_power_diagnostic=False,camera_verified_analog_adoption=True,camera_digital_off_guard_preserved=True,parent_manifest_sha256=sha(B/'manifest.json'),camera_report_sha256=sha(D/'camera-adopt1/report.json'),input_report_sha256=sha(D/'input-camera-adopt1/report.json'))
m['files']=[dict(name=f.name,bytes=f.stat().st_size,sha256=sha(f)) for f in sorted(P.iterdir())];(P/'manifest.json').write_text(json.dumps(m,indent=2)+'\n');print(json.dumps({'passed':True,'profile':m['profile_directory'],'manifest_sha256':sha(P/'manifest.json'),'early_watchdog_seconds':16,'runtime_deadline':None,'physical_writes':False,'camera_bytes':cr['bytes'],'old_input_rebuild_verified':ir['old_rebuild_byte_identical'],'input_entry_addresses_unchanged':ir['entry_addresses_unchanged']},indent=2))
