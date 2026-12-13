"""Build guarded 7E18 final-restart profiles from private local inputs."""
from pathlib import Path
from types import SimpleNamespace
import argparse,hashlib,json,re,shutil,struct,sys,zlib
R=Path(__file__).resolve().parents[1];sys.path.insert(0,str(R))
from applehv.restart_trace import build_trace
from applehv.uboot_guard import crc32_guard,guarded_boot
from scripts.build_pinephone_xnu_native_buttons import build
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_jumpdrive_native_selector import command_from_legacy
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--mode',choices=('trial','normal'),required=True)
for option in ('accepted','original-kernel','input-args','baseline-input-kernel','el2-dir','out'):
 parser.add_argument('--'+option,type=Path,required=True)
opts=parser.parse_args();mode=opts.mode;normal=mode=='normal'
B=opts.accepted.resolve();original_kernel=opts.original_kernel.resolve()
input_args=opts.input_args.resolve();baseline_input_kernel=opts.baseline_input_kernel.resolve()
el2_dir=opts.el2_dir.resolve();O=opts.out.resolve();P=O/'profile'
work_root=(R/'work').resolve()
if not all(path.is_relative_to(work_root) for path in
           (B,original_kernel,input_args,baseline_input_kernel,el2_dir,O)):
 parser.error('all inputs and output must be beneath ignored work/')
if O.exists():
 parser.error('output directory already exists')
O.mkdir();P.mkdir()
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
m=json.loads((B/'manifest.json').read_text())
for e in m['files']:assert sha(B/e['name'])==e['sha256']
r=build_trace(original_kernel,B/'kernel.bin',O/'reset',native_policy=B/'policy.bin',native_storage=B/'storage.bin',normal_profile=normal,ordinary_selector=True)
a=json.loads(input_args.read_text());a.pop('hardware_trial_plan',None);a.update(out=str(O/'input'),restart_trace_plan=str(O/'reset/plan.json'))
for k in ('stock_kernel','timer','kernel','out','poweroff_storage','poweroff_policy','restart_trace_plan'):
 a[k]=Path(a[k]).resolve()
 if not a[k].is_relative_to(work_root): parser.error(f'input path outside ignored work/: {k}')
ir=build(SimpleNamespace(**a));(O/'input/args.json').write_text(json.dumps({k:str(v) if isinstance(v,Path) else v for k,v in a.items()},indent=2)+'\n')
old=baseline_input_kernel.read_bytes();new=(O/'input/kernel.bin').read_bytes();kernel=bytearray((O/'reset/kernel.bin').read_bytes());base=(B/'kernel.bin').read_bytes()
assert len(old)==len(new)==len(kernel)==len(base)
for i,(before,after) in enumerate(zip(old,new)):
 if before!=after:assert kernel[i]==before;kernel[i]=after
(O/'kernel-ram.bin').write_bytes(kernel)
words=[dict(physical_address=0x50000000+i,before=int.from_bytes(base[i:i+4],'little'),after=int.from_bytes(kernel[i:i+4],'little')) for i in range(0,len(base),4) if base[i:i+4]!=kernel[i:i+4]]
module=bytearray((B/'module.bin').read_bytes());module[0x9000:]=(O/'input/timer.bin').read_bytes()[0x9000:]
(P/'module.bin').write_bytes(module)
e=json.loads((el2_dir/'report.json').read_text());assert not e['firmware_called'] and e['direct_reset_timeout_ms']==1000
for name,digest in e['sources'].items():assert sha(R/name)==digest
policy=bytearray((O/'reset/policy.bin').read_bytes());assert not any(policy[0xc800:0xe000]);code=(el2_dir/'trace.bin').read_bytes();assert len(code)==e['bytes'];policy[0xc800:0xc800+len(code)]=code
(P/'policy.bin').write_bytes(policy);shutil.copyfile(O/'reset/trace.bin',P/'trace.bin')
if normal:
 for f in B.iterdir():
  if f.name not in ('manifest.json','module.bin','policy.bin','native.guarded.cmd','native.guarded.scr'):shutil.copyfile(f,P/f.name)
profile='/profiles/iphone313' if normal else '/profiles/iphone313-el2-trial2'
commands=['gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107','test "${devtype}" = "mmc" && test "${devnum}" = "1" && test "${distro_bootpart}" = "3"']
loaders=[];policy_words=[]
for line in (B/'native.guarded.cmd').read_text().splitlines():
 match=re.match(r'if fatload .* (0x[0-9a-f]+) /profiles/iphone313/([^;]+); then',line)
 if match:
  address=int(match[1],16);name=match[2];path=profile+'/'+name if name in ('module.bin','policy.bin') or normal else '/profiles/iphone313/'+name
  data=(P/name).read_bytes() if (P/name).exists() else (B/name).read_bytes()
  commands += [f'fatload ${{devtype}} ${{devnum}}:${{distro_bootpart}} {address:#x} {path}',f'test "${{filesize}}" = "{len(data):x}"',crc32_guard(address,data)]
  loaders.append(dict(name=name,address=address,bytes=len(data),sha256=hashlib.sha256(data).hexdigest(),crc32=zlib.crc32(data),path=path))
 elif line.startswith('mw.l 0x5083e1'):policy_words.append(line.split(' || ')[0])
commands+=policy_words
commands += [f'fatload ${{devtype}} ${{devnum}}:${{distro_bootpart}} {r["base"]-0xc0000000+0x50000000:#x} {profile}/trace.bin',f'test "${{filesize}}" = "{r["bytes"]:x}"',crc32_guard(r['base']-0xc0000000+0x50000000,(P/'trace.bin').read_bytes())]
for w in words+e['initializer_ram_word_checks']:commands.append(f'itest.l *{w["physical_address"]:#x} == {w["before"]:#x}')
for w in words+e['initializer_ram_word_checks']:commands.append(f'mw.l {w["physical_address"]:#x} {w["after"]:#x} 1 && itest.l *{w["physical_address"]:#x} == {w["after"]:#x}')
initializer=bytearray((B/'initializer.bin').read_bytes())
for w in e['initializer_ram_word_checks']:
 off=w['physical_address']-0x40080000;assert struct.unpack_from('<I',initializer,off)[0]==w['before'];struct.pack_into('<I',initializer,off,w['after'])
assert hashlib.sha256(initializer).hexdigest()==e['initializer_ram_sha256']
commands += [crc32_guard(0x50000000,kernel),crc32_guard(0x40080000,initializer),'mw.l 0x01c20cb4 0 && mw.l 0x01c20cb8 0','test -z "${bootargs}" || setenv bootargs','test -z "${bootargs}"']
command='setenv stdout serial\nsetenv stderr serial\necho AppleHV 7E18 profile loaded;\n'+guarded_boot(commands)
(P/'native.guarded.cmd').write_text(command);(P/'native.guarded.scr').write_bytes(legacy_script(command));assert command_from_legacy((P/'native.guarded.scr').read_bytes())==command
meta=dict(m) if normal else {}
meta.update(version=1,profile='iphone313' if normal else '7E18-explicit-final-restart-test',build='7E18',accepted_base=str(B),accepted_base_manifest_sha256=sha(B/'manifest.json'),accepted_profile_unchanged=True,ready_to_boot=True,hardware_executed=False,explicit_restart_diagnostic=not normal,explicit_completion_reboot=False,explicit_trial_recovery=False,ordinary_selector=True,timed_watchdog=False,publication_enabled=False,apple_userland_words_modified=0,signature_checks_modified=False,cpu_clock_changed=False,final_reset_watchdog=True,final_reset_timeout_ms=2000,direct_el2_reset_timeout_ms=1000,firmware_reset_calls=False,kernel_ram_word_checks=words,initializer_ram_word_checks=e['initializer_ram_word_checks'],kernel_ram_sha256=hashlib.sha256(kernel).hexdigest(),initializer_ram_sha256=hashlib.sha256(initializer).hexdigest(),ram_crc32_guards=True,booti_gated_on_all_checks=True,crc_scratch_address=0x4f7fff00,loaders=loaders,restart_trace_plan=dict(path=str(O/'reset/plan.json'),sha256=sha(O/'reset/plan.json')),el2_report=dict(path=str(el2_dir/'report.json'),sha256=sha(el2_dir/'report.json')),source_hashes=r['sources'],script_bytes=(P/'native.guarded.scr').stat().st_size,script_sha256=sha(P/'native.guarded.scr'),storage_policy='Only isolated private 7E18 data is writable',normal_profile=normal)
meta['source_hashes']['applehv/uboot_guard.py']=sha(R/'applehv/uboot_guard.py')
meta['files']=[dict(name=f.name,bytes=f.stat().st_size,sha256=sha(f)) for f in sorted(P.iterdir())]
(P/'manifest.json').write_text(json.dumps(meta,indent=2)+'\n')
report=dict(passed=True,mode=mode,hardware_accessed=False,manifest_sha256=sha(P/'manifest.json'),files=len(list(P.iterdir())),script_bytes=meta['script_bytes'],staged_bytes=sum(f.stat().st_size for f in P.iterdir()),input_module_bytes=ir['module_bytes'],input_slot_bytes=0x7000,kernel_ram_words=len(words),firmware_called=False,runtime_watchdog=False,ordinary_selector=True)
(O/'preparation.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
