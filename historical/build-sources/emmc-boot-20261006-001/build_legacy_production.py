"""Prepare isolated manual-camera/halt legacy profiles, without device writes."""
from pathlib import Path
import hashlib,json,re,subprocess,sys
R=Path.cwd();D=R/'work/emmc-boot-20261006-001';O=R/'work/owner-feedback-20261005-001';H=R/'work/queued-candidates-20261006-001'
sys.path.insert(0,str(R))
from applehv.uboot_guard import crc32_guard,guarded_boot,pinephone_production_handoff
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
profiles=[('m68ap',O/'m68-manual-halt-profile2',H/'m68-production-timer1','8ab6ec27f713d9d1ab1e22c2c50bd4ba341658927784dd79729533a90a511799'),('n45ap',O/'live-boot-files/native',H/'n45-production-timer1','7c0213d738b61990fc6645dc45ab78b3b7ff3f1f6c82d9db254965e973b61025')]
results={}
for code,base,timer,expected_kernel in profiles:
 P=D/(code+'-emmc-production1');assert not P.exists()
 m=json.loads((base/'manifest.json').read_text());normal=json.loads((timer/'report.json').read_text());assert normal['passed'] and normal['production'] and not normal['boot_runtime_watchdog_arm']
 for path,digest in normal['source_sha256'].items():assert sha(R/path)==digest,path
 if code=='m68ap':
  for e in m['files']:assert sha(base/e['name'])==e['sha256'] and (base/e['name']).stat().st_size==e['bytes']
 script=command_from_legacy((base/'native.guarded.scr').read_bytes())
 loads=re.findall(r'fatload (?:\$\{devtype\} \$\{devnum\}:\$\{distro_bootpart\}|mmc 1:3) (0x[0-9a-f]+) (/(?:profiles/m68ap|native)/([A-Za-z0-9.-]+))',script)
 assert len(loads)==12 and len({name for _,_,name in loads})==12
 replacements={'timer.bin':timer/'timer.bin'}
 if code=='n45ap':replacements['kernel.bin']=O/'n45-halt2/kernel.bin'
 assert sha(replacements.get('kernel.bin',base/'kernel.bin'))==expected_kernel==normal['kernel_input_sha256']
 assert sha(timer/'timer.bin')==normal['timer_sha256']
 P.mkdir();steps=['setenv stdout serial','setenv stderr serial','gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107','mw.b 0x50670000 0 0x70000'];loaders=[]
 for address,oldpath,name in loads:
  source=replacements.get(name,base/name);data=source.read_bytes();subprocess.run(['cp','--reflink=always',str(source),str(P/name)],check=True)
  path='/profiles/'+P.name+'/'+name;steps += [f'fatload mmc 1:3 {address} {path}',f'test "${{filesize}}" = "{len(data):x}"',crc32_guard(int(address,16),data)]
  loaders.append({'name':name,'address':address,'path':path,'bytes':len(data),'sha256':sha(source)})
 steps += pinephone_production_handoff()+['test -z "${bootargs}" || setenv bootargs','test -z "${bootargs}"',f'echo AHV_EMMC_PRODUCTION {code} boot-runtime-watchdog=off']
 command=guarded_boot(steps);(P/'native.guarded.cmd').write_text(command);(P/'native.guarded.scr').write_bytes(legacy_script(command));assert command_from_legacy((P/'native.guarded.scr').read_bytes())==command
 result={'schema_version':1,'profile':P.name,'profile_directory':'profiles/'+P.name,'build':'4A102','guest_product':'iPhone1,1' if code=='m68ap' else 'iPod1,1','normal_profile':True,'explicit_trial':False,'physical_executed':False,'selector_enabled':False,'physical_writes_enabled':True,'writes_volatile_only':False,'boot_runtime_watchdog':False,'runtime_cutoff_seconds':None,'auto_camera_replay':False,'parent_manifest_sha256':sha(base/'manifest.json'),'production_timer_report_sha256':sha(timer/'report.json'),'loaders':loaders,'production_handoff':pinephone_production_handoff(),'cpu_clock_changed':False,'old_primary_profiles_modified':False,'raw_region_writes':False,'pending':['Tow-Boot COW trial','menu boot and owner acceptance','clean post-run recovery'],'files':[{'name':f.name,'bytes':f.stat().st_size,'sha256':sha(f)} for f in sorted(P.iterdir())]}
 (P/'manifest.json').write_text(json.dumps(result,indent=2)+'\n');assert all(sha(P/e['name'])==e['sha256'] for e in result['files'])
 results[code]={'passed':True,'profile_directory':result['profile_directory'],'manifest_sha256':sha(P/'manifest.json'),'script_sha256':sha(P/'native.guarded.scr'),'kernel_sha256':sha(P/'kernel.bin'),'timer_sha256':sha(P/'timer.bin'),'device_access':False,'boot_runtime_watchdog':False,'auto_camera_replay':False,'physical_executed':False}
(D/'legacy-production-build1.json').write_text(json.dumps(results,indent=2)+'\n');print(json.dumps(results,indent=2))
