"""Compose the accepted 7E18 payloads into an isolated, watchdog-off daily profile."""
from pathlib import Path
import hashlib,json,re,subprocess,sys
R=Path.cwd();D=R/'work/emmc-boot-20261006-001';B=R/'work/owner-feedback-20261005-001/profile-trial5';P=D/'iphone313-emmc-production2'
assert not P.exists();sys.path.insert(0,str(R))
from applehv.uboot_guard import guarded_boot,pinephone_production_handoff
from scripts.build_jumpdrive_native_selector import command_from_legacy
from scripts.build_pinephone_uboot_bundle import legacy_script
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
assert sha(B/'manifest.json')=='13fce8bce9320f332022bbaa8d05fcad438011622a632b3a62a9265ee239c682'
m=json.loads((B/'manifest.json').read_text());assert m['normal_profile'] and m['trigger_polls']==0 and m['physical_writes_enabled'] and not m['timed_watchdog']
assert m['allocator_frontier']=='0x50900000' and not m['kernel_ram_word_checks'] and not m['initializer_ram_word_checks']
P.mkdir()
for e in m['files']:
 assert Path(e['name']).name==e['name'] and sha(B/e['name'])==e['sha256'] and (B/e['name']).stat().st_size==e['bytes']
 if e['name'] not in ('native.guarded.cmd','native.guarded.scr'):
  subprocess.run(['cp','--reflink=always',str(B/e['name']),str(P/e['name'])],check=True)
command=command_from_legacy((B/'native.guarded.scr').read_bytes());assert command==(B/'native.guarded.cmd').read_text()
header,_,_=command.partition('setenv ahv_boot_guard 1\n')
commands=re.findall(r'^  if (.*); then$',command,re.M);assert len(commands)==51
retired='mw.l 0x01c20cb4 0 && mw.l 0x01c20cb8 0';assert commands.count(retired)==1
idx=commands.index(retired);commands[idx:idx+1]=pinephone_production_handoff()
# The owner's accepted COW relocation clears these same exclusively reserved
# driver slots before loading the shorter input/camera images and their BSS.
commands.insert(2,'mw.b 0x50840000 0 0xc0000')
old='/profiles/iphone313-feedback-trial5';new='/profiles/'+P.name
commands=[x.replace(old+'/',new+'/') for x in commands]
command=header+guarded_boot(commands)
assert old not in command and retired not in command and command.count('setexpr.l')==1
(P/'native.guarded.cmd').write_text(command);(P/'native.guarded.scr').write_bytes(legacy_script(command))
assert command_from_legacy((P/'native.guarded.scr').read_bytes())==command
m.update(profile=P.name,profile_directory='profiles/'+P.name,normal_profile=True,explicit_trial=False,
         boot_method='eMMC visible menu, isolated AHVBOOT production directory',
         accepted_parent_manifest_sha256=sha(B/'manifest.json'),
         production_handoff=pinephone_production_handoff(),runtime_watchdog=False,
         watchdog_script={'armed':False,'cfg_write':None,'mode_write':'read-modify-write: clear enable bit only','rtc_record':'clear and verify'},
         script_bytes=(P/'native.guarded.scr').stat().st_size,script_sha256=sha(P/'native.guarded.scr'),
         driver_slot_zeroing={'physical':'0x50840000','bytes':786432,'before_driver_loads':True},
         pending=['SD-free menu boot and owner UI/Camera check','clean post-run recovery','ordinary native restart'],
         profile_build_script={'path':str(Path(__file__).resolve()),'sha256':sha(__file__)})
for e in m['loaders']:e['path']=e['path'].replace(old+'/',new+'/')
m['files']=[{'name':f.name,'bytes':f.stat().st_size,'sha256':sha(f)} for f in sorted(P.iterdir())]
m['source_hashes']['applehv/uboot_guard.py']=sha(R/'applehv/uboot_guard.py')
m['watchdog_irq_recovery']['inactive_guard']='Pets only when CFG=1 and MODE=0xb1; the loader clears MODE enable, so this guard remains false.'
m['fresh_emmc_data_baseline']={'path':'work/queued-candidates-20261006-001/recovery-initial/data-after.hfsx','sha256':'e874c0dc809833a773085d24e082619b6361508c23e69371f795a9e4fa386a3b','whole_window_sha256':'102fa845204385c8fd11029ad2e05d416947fba7f8990de229c52423acf305e9'}
assert sha(R/m['fresh_emmc_data_baseline']['path'])==m['fresh_emmc_data_baseline']['sha256']
(P/'manifest.json').write_text(json.dumps(m,indent=2)+'\n')
assert all(sha(P/e['name'])==e['sha256'] for e in m['files'])
r={'passed':True,'manifest_sha256':sha(P/'manifest.json'),'directory':m['profile_directory'],
   'kernel_payload_unchanged':sha(P/'kernel.bin')==sha(B/'kernel.bin'),
   'activation_module_unchanged':sha(P/'module.bin')==sha(B/'module.bin'),
   'camera_input_storage_policy_unchanged':all(sha(P/n)==sha(B/n) for n in ('camera.bin','input.bin','storage.bin','policy.bin')),
   'initializer_unchanged':sha(P/'initializer.bin')==sha(B/'initializer.bin'),
   'script_bytes':m['script_bytes'],'physical_writes_enabled':True,'runtime_watchdog':False,
   'old_primary_profiles_modified':False,'apple_userland_text_words_modified':0,'cpu_clock_changed':False,
   'source_only_reversible_directory_preparation':True}
(D/'production313-build2.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2))
