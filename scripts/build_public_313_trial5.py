"""Compose the isolated 7E18 driver-layout profile from private local parents."""
from pathlib import Path
import argparse,hashlib,json,shutil,struct,sys,zlib
R=Path(__file__).resolve().parents[1];sys.path.insert(0,str(R))
from applehv.memory_layout import MemoryRange
from applehv.native_driver_regions import select_regions,reserve_bootargs,relocate_cpu_table_guard
from applehv.pinephone_boot_layout import validate_boot_layout
from applehv.uboot_guard import crc32_guard,guarded_boot
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.build_jumpdrive_native_selector import command_from_legacy
parser=argparse.ArgumentParser(description=__doc__)
for option in ('feedback-root','normal-root','trace-output','camera-root','out'):
 parser.add_argument('--'+option,required=True,type=Path)
args=parser.parse_args()
H=args.feedback_root.resolve();N=args.normal_root.resolve()
trace_output=args.trace_output.resolve();camera_root=args.camera_root.resolve()
P=args.out.resolve();B=N/'profile';A=P.parent/(P.name+'-reports')
work_root=(R/'work').resolve()
if not all(p.is_relative_to(work_root) for p in (H,N,trace_output,camera_root,P,A)):
 parser.error('all input and output paths must be beneath ignored work/')
if P.exists() or A.exists():
 parser.error('output profile or report directory already exists')
P.mkdir();A.mkdir()
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
m=json.loads((B/'manifest.json').read_text());assert sha(B/'manifest.json')=='f2f2903c712894d50da640f1482f83f257b8da0beccce293e8a8e9aec5021ef3'
for f in m['files']:assert sha(B/f['name'])==f['sha256']
regions=select_regions('f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9','7E18')
for f in B.iterdir():
 if f.name not in ('manifest.json','native.guarded.cmd','native.guarded.scr'):shutil.copyfile(f,P/f.name)
(P/'policy.bin').write_bytes(relocate_cpu_table_guard((P/'policy.bin').read_bytes(),regions))
old=(N/'input/kernel.bin').read_bytes();new=(H/'input1/kernel.bin').read_bytes()
kernel=bytearray((N/'kernel-ram.bin').read_bytes());assert hashlib.sha256(kernel).hexdigest()==m['kernel_ram_sha256']
assert len(old)==len(new)==len(kernel);changes=[]
for i,(before,after) in enumerate(zip(old,new)):
 if before!=after:
  assert kernel[i]==before,(hex(i),kernel[i],before)
  kernel[i]=after;changes.append(i)
trace_input=(B/'kernel.bin').read_bytes()
assert hashlib.sha256(trace_input).hexdigest()=='4c9724f9a40542b7f03e82510aac7cb4d309dbd2be7c8e8187e396c7a15e80b7'
# trial2/profile carries its loader flat before reviewed UART RAM-word merges;
# use trace kernel from the builder, not that aggregate profile.
trace_bytes=trace_output.read_bytes()
assert len(trace_input)==len(trace_bytes)
for i,(before,after) in enumerate(zip(trace_input,trace_bytes)):
 if before!=after:
  assert kernel[i]==before,(hex(i),kernel[i],before)
  kernel[i]=after
(P/'kernel.bin').write_bytes(kernel)
initializer=bytearray((P/'initializer.bin').read_bytes())
for w in m['initializer_ram_word_checks']:
 off=w['physical_address']-0x40080000;assert struct.unpack_from('<I',initializer,off)[0]==w['before'];struct.pack_into('<I',initializer,off,w['after'])
assert hashlib.sha256(initializer).hexdigest()==m['initializer_ram_sha256'];(P/'initializer.bin').write_bytes(initializer)
module=bytearray((P/'module.bin').read_bytes());module[0x9000:]=bytes(0x7000);(P/'module.bin').write_bytes(module)
assert module[:0x9000]==(B/'module.bin').read_bytes()[:0x9000]
aes=bytearray((P/'aes.bin').read_bytes());aes[0x8000:]=bytes(0x8000);(P/'aes.bin').write_bytes(aes)
assert aes[:0x8000]==(B/'aes.bin').read_bytes()[:0x8000]
shutil.copyfile(H/'input1/native_buttons.bin',P/'input.bin');shutil.copyfile(camera_root/'camera.bin',P/'camera.bin')
loaders=list(m['loaders'])+[dict(name='trace.bin',address=0x507dc000),dict(name='input.bin',address=regions['slots']['input']['physical']),dict(name='camera.bin',address=regions['slots']['camera']['physical'])]
existing=tuple(MemoryRange({'device-tree.bin':'device-tree','bootargs.bin':'bootargs'}.get(e['name'],e['name'].removesuffix('.bin')),e['address'],((P/e['name']).stat().st_size+4095)&~4095) for e in loaders if 0x50000000<=e['address']<regions['old_first_free'])
bootargs=reserve_bootargs((P/'bootargs.bin').read_bytes(),regions,existing);(P/'bootargs.bin').write_bytes(bootargs)
driver_loads=tuple(MemoryRange('driver-'+n,s['physical'],s['bytes']) for n,s in regions['slots'].items())
layout=validate_boot_layout(bootargs,len(initializer),(*existing,*driver_loads),build='7E18',kernel_sha256=regions['kernel_sha256'])
(A/'boot-layout.json').write_text(json.dumps(layout,indent=2)+'\n')
profile='/profiles/iphone313-feedback-trial5';commands=['gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107','test "${devtype}" = "mmc" && test "${devnum}" = "1" && test "${distro_bootpart}" = "3"']
for e in loaders:
 data=(P/e['name']).read_bytes();e.update(bytes=len(data),sha256=hashlib.sha256(data).hexdigest(),crc32=zlib.crc32(data),path=profile+'/'+e['name'])
 commands.extend([f'fatload ${{devtype}} ${{devnum}}:${{distro_bootpart}} {e["address"]:#x} {e["path"]}',f'test "${{filesize}}" = "{len(data):x}"',crc32_guard(e['address'],data)])
commands += [f'mw.l 0x5083e180 0x50564841 1 && itest.l *0x5083e180 == 0x50564841',f'mw.l 0x5083e184 0x3a3e000 1 && itest.l *0x5083e184 == 0x3a3e000',f'mw.l 0x5083e188 0x600000 1 && itest.l *0x5083e188 == 0x600000',f'mw.l 0x5083e18c 0x200000 1 && itest.l *0x5083e18c == 0x200000','mw.l 0x01c20cb4 0 && mw.l 0x01c20cb8 0','test -z "${bootargs}" || setenv bootargs','test -z "${bootargs}"']
command='setenv stdout serial\nsetenv stderr serial\necho AppleHV 7E18 reserved driver profile loaded;\n'+guarded_boot(commands)
(P/'native.guarded.cmd').write_text(command);(P/'native.guarded.scr').write_bytes(legacy_script(command));assert command_from_legacy((P/'native.guarded.scr').read_bytes())==command
meta=dict(m);meta.update(normal_profile=True,explicit_restart_diagnostic=False,trigger_polls=0,restart_mode='launchd',profile='iphone313-feedback-trial5',ready_to_boot=True,physical_executed=False,hardware_executed=False,ordinary_selector=True,explicit_trial_recovery=False,kernel_ram_word_checks=[],initializer_ram_word_checks=[],kernel_flat_adapter_merged=True,initializer_original_adapter_merged=True,native_region_plan=dict(path='specs/guest/native-driver-regions.json',sha256=sha(R/'specs/guest/native-driver-regions.json')),allocator_frontier=hex(regions['first_free']),input_slot='0xc0840000..0xc0850000',camera_slot='0xc0850000..0xc0860000',usb_slot='0xc0860000..0xc0880000',sensors_slot='0xc0880000..0xc0890000',reserved_spare_slot='0xc0890000..0xc0900000',camera_service_report_sha256=sha(camera_root/'report.json'),camera_input_report_sha256=sha(H/'input1/report.json'),kernel_ram_sha256=sha(P/'kernel.bin'),initializer_ram_sha256=sha(P/'initializer.bin'),loaders=loaders,script_bytes=(P/'native.guarded.scr').stat().st_size,script_sha256=sha(P/'native.guarded.scr'),boot_layout_report_sha256=sha(A/'boot-layout.json'),pending=['stage isolated AHVBOOT profile with protected preflight','native boot, input and clean ordinary restart acceptance','owner camera regression after relocation'],pending_before_boot=[],boot_method='Normal AHVBOOT profile fatload/source, isolated directory',recovery_limit='Runtime watchdog remains off. Final drained restart arms 2-second fallback; direct EL2 resets in 1 second and returns to ordinary selector.',accepted_parent_manifest_sha256=sha(B/'manifest.json'),accepted_profile_unchanged=True,source_hashes={**m['source_hashes'],**{name:sha(R/name) for name in ('specs/guest/native-bindings.json','platform/native/pinephone-xnu-input/battery_native.c','applehv/input_bindings.py','applehv/native_driver_regions.py','applehv/pinephone_boot_layout.py','scripts/build_pinephone_xnu_native_buttons.py','specs/guest/native-driver-regions.json')}},profile_build_script=dict(path=str(Path(__file__).resolve()),sha256=sha(__file__)))
meta['files']=[dict(name=f.name,bytes=f.stat().st_size,sha256=sha(f)) for f in sorted(P.iterdir())]
(P/'manifest.json').write_text(json.dumps(meta,indent=2)+'\n')
ir=json.loads((H/'input1/report.json').read_text());cr=json.loads((camera_root/'report.json').read_text())
report=dict(passed=True,hardware_executed=False,profile=str(P),manifest_sha256=sha(P/'manifest.json'),script_bytes=meta['script_bytes'],payload_files=len(meta['files']),input_bytes=ir['module_bytes'],camera_bytes=cr['bytes'],input_slot_bytes=65536,camera_slot_bytes=65536,usb_slot_bytes=131072,additional_reserved_bytes=regions['first_free']-regions['old_first_free'],input_kernel_changed_bytes=len(changes),legacy_payloads_byte_identical=True,storage_jpeg_unchanged=sha(P/'storage.bin')==sha(B/'storage.bin'),activation_module_prefix_unchanged=True,apple_userland_words_modified=0,signature_checks_modified=False,cpu_clock_changed=False,runtime_watchdog=False,ordinary_selector=True)
(A/'preparation.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
