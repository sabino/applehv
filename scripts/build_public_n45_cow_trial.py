"""Build the N45 4A102 COW trial from checked, private local parents."""
from pathlib import Path
import argparse,json,hashlib,struct,subprocess,sys,shutil
R=Path(__file__).resolve().parents[1];sys.path.insert(0,str(R))
parser=argparse.ArgumentParser(description=__doc__)
for option in ('accepted','cow-storage','halt','watchdog','stall','out'):
 parser.add_argument('--'+option,required=True,type=Path)
args=parser.parse_args()
B=args.accepted.resolve();C=args.cow_storage.resolve()
halt=args.halt.resolve();watchdog=args.watchdog.resolve()
stall=args.stall.resolve();P=args.out.resolve()
work_root=(R/'work').resolve()
if not all(path.is_relative_to(work_root) for path in (B,C,halt,watchdog,stall,P)):
 parser.error('all inputs and output must be beneath ignored work/')
if P.exists():
 parser.error('output directory already exists')
P.mkdir()
from scripts.patch_pinephone_xnu_psci_restart import thumb_branch
from applehv.uboot_guard import crc32_guard,guarded_boot
from scripts.build_pinephone_uboot_bundle import legacy_script
sha=lambda b:hashlib.sha256(b).hexdigest();commands=[]
def run(*args):
 v=list(map(str,args));commands.append(v);return subprocess.check_output(v,stderr=subprocess.STDOUT)
# Relink the already checked N45 halt adapter for the same authoritative COW drain.
report=json.loads((halt/'report.json').read_text());assert all(sha((R/n).read_bytes())==v for n,v in report['source_sha256'].items())
header=(halt/'bindings.h').read_text();assert header.count('0xc06802c1u')==1;(P/'bindings.h').write_text(header.replace('0xc06802c1u','0xc0680159u'))
flags=['--target=armv8a-none-eabi','-mcpu=cortex-a53','-mthumb','-mfloat-abi=soft','-mfpu=none','-ffixed-r9','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-Oz','-Wall','-Wextra','-Werror','-I',R/'platform/native/pinephone-xnu-input','-include',P/'bindings.h']
run('clang',*flags,'-c',R/'platform/native/pinephone-xnu-input/legacy_halt.c','-o',P/'legacy_halt.c.o')
run('ld.lld','-T',halt/'halt.ld','--entry=ahv_legacy_halt_entry',halt/'legacy_halt.S.o',P/'legacy_halt.c.o',halt/'poweroff.c.o','-o',P/'halt.elf')
assert not run('llvm-nm','-u',P/'halt.elf').strip();run('llvm-objcopy','-O','binary',P/'halt.elf',P/'halt.bin');payload=(P/'halt.bin').read_bytes();assert len(payload)==report['payload_bytes']
t=bytearray((watchdog/'timer.bin').read_bytes());original=(halt/'timer.bin').read_bytes();before=(halt/'halt.bin').read_bytes();assert t[0x7c00:0x7c00+len(before)]==before
t[0x7c00:0x7c00+len(payload)]=payload
values={0x8808:(0xc0683634,0xc0683430),0x884c:(0xc06802c1,0xc0680159),0x8d24:(0xc068091d,0xc06807f9),0x8d48:(0xc068121d,0xc0681255),0x8d4c:(0xc0681229,0xc0681261)}
found={at:v for at in range(0x8000,len(t),4) if 0xc0680000<=(v:=struct.unpack_from('<I',t,at)[0])<0xc0688000};assert found=={a:x for a,(x,y) in values.items()},found
for at,(x,y) in values.items():assert struct.unpack_from('<I',t,at)[0]==x;struct.pack_into('<I',t,at,y)
(P/'timer.bin').write_bytes(t);shutil.copyfile(C/'storage.bin',P/'storage.bin')
k=bytearray((halt/'kernel.bin').read_bytes());oldkernel=(B/'kernel.bin').read_bytes()
# Preserve the original read-only media policy at a non-overlapping COW stub.
at=0x45a7a8;oldword=oldkernel[at:at+4]
# This accepted N45 instruction has the same policy stub form as M68; decode it.
from applehv.trial_watchdog_bindings import thumb_branch_target
oldstub=thumb_branch_target(0xc045a7a8,oldword);offset=oldstub-0xc0680000
storage=(B/'storage.bin').read_bytes();stub=storage[offset:offset+18]
assert 0<=offset and len(stub)==18 and sha(stub[:14])=='a67c92e653ac6e77de2a9581f4c7afbe0a85189ca292e772a46798ccdc9639f3' and stub[-4:]==thumb_branch(oldstub+14,0xc045a7ac)
assert (P/'storage.bin').read_bytes()[0x6428:0x6436]==stub[:14]
k[at:at+4]=thumb_branch(0xc045a7a8,0xc0686428)
(P/'kernel-ram.bin').write_bytes(k)
initial=(watchdog/'initializer.bin').read_bytes();proof=(stall/'initializer.bin').read_bytes();steps=['setenv stdout serial','setenv stderr serial','gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107'];loaders=[]
assets=[('initializer.bin',0x40080000),('kernel.bin',0x50000000),('device-tree.bin',0x50670000),('bootargs.bin',0x50678000),('storage.bin',0x50680000),('display.bin',0x506a0000),('audio.bin',0x506b0000),('console.bin',0x506c0000),('timer.bin',0x506d0000),('board.dtb',0x4fa00000),('applelogo-grey.bin',0x43008000),('applelogo-xrgb8888.bin',0x57f00000)]
for name,address in assets:
 path='/native/'+name;data=(B/name).read_bytes();desired=data
 if name in ('storage.bin','timer.bin'):path='/profiles/n45-halt-cow-trial2/'+name;data=(P/name).read_bytes();desired=data
 if name=='initializer.bin':path='/profiles/early-stall-proof1/initializer.bin';data=proof;desired=initial
 if name=='kernel.bin':desired=k
 steps += [f'fatload mmc 1:3 {address:#x} {path}',f'test "${{filesize}}" = "{len(data):x}"',crc32_guard(address,data)]
 if data!=desired:
  diff=[i for i in range(0,len(data),4) if data[i:i+4]!=desired[i:i+4]]
  assert len(data)==len(desired) and (all(0x3c6ec<=i<0x3c9e0 for i in diff) if name=='initializer.bin' else set(diff)=={0x14b8b0,0x45a7a8}),diff
  for i in diff:
   x=struct.unpack_from('<I',data,i)[0];y=struct.unpack_from('<I',desired,i)[0];steps += [f'itest.l *{address+i:#x} == {x:#x}',f'mw.l {address+i:#x} {y:#x} 1 && itest.l *{address+i:#x} == {y:#x}']
  steps += [crc32_guard(address,desired)]
 loaders.append(dict(name=name,address=hex(address),path=path,bytes=len(data),loaded_sha256=sha(data),ram_sha256=sha(desired)))
steps += ['test -z "${bootargs}" || setenv bootargs','test -z "${bootargs}"','echo AHV_N45_HALT_COW_TRIAL physical-writes=0','mw.l 0x01f00100 0x5ab946a5']
c=guarded_boot(steps);(P/'native.guarded.cmd').write_text(c);(P/'native.guarded.scr').write_bytes(legacy_script(c))
# Only the delta boot files are copied to AHVBOOT; builds stay on the host.
names=('storage.bin','timer.bin','native.guarded.cmd','native.guarded.scr');m=dict(profile='n45-halt-cow-trial2',build='4A102',explicit_trial=True,physical_writes_enabled=False,writes_volatile_only=True,volatile_data_bytes=33554432,boot_watchdog_seconds=16,runtime_cutoff_seconds=None,production_changed=False,physical_executed=False,loaders=loaders,kernel_ram_sha256=sha(k),initializer_ram_sha256=sha(initial),halt_adapter_source_unchanged=True,authoritative_cow_drain='0xc0680159',protected_regions_writable=False,files=[dict(name=n,bytes=(P/n).stat().st_size,sha256=sha((P/n).read_bytes())) for n in names]);(P/'manifest.json').write_text(json.dumps(m,indent=2)+'\n')
(P/'report.json').write_text(json.dumps(dict(passed=True,commands=commands,cow_report_sha256=sha((C/'report.json').read_bytes()),watchdog_report_sha256=sha((watchdog/'report.json').read_bytes()),halt_payload_sha256=sha(payload),files=m['files']),indent=2)+'\n');print('N45 COW delta ready')
