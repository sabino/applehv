"""Build the 7E18 QEMU-only AES parent from checked local inputs."""
from pathlib import Path
import argparse,hashlib,json,shutil,struct,subprocess,sys
R=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(R))
from applehv.native_bindings import TABLE,select_bindings,aes_addresses,emit_aes_layout
from applehv.device_tree import remove_apple_property_bytes
from applehv.kernel_entry import CONTRACTS
parser=argparse.ArgumentParser(description=__doc__)
for name in ('base','original','crypto-build','out'):
 parser.add_argument('--'+name,type=Path,required=True)
args=parser.parse_args()
BASE,K,crypto_build,O=(getattr(args,name).resolve() for name in ('base','original','crypto_build','out'))
work_root=(R/'work').resolve()
if not all(path.is_relative_to(work_root) for path in (BASE,K,crypto_build,O)):
 parser.error('all inputs and output must be beneath ignored work/')
if O.exists(): parser.error('output directory already exists')
PUBLIC=crypto_build/'crypto.o'
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
if sha(K)!=CONTRACTS['7E18'].kernel_sha256:
 parser.error('original kernel does not match exact 7E18 contract')
profile=select_bindings(sha(K),'7E18');addresses=aes_addresses(profile)
public=json.loads((crypto_build/'report.json').read_text());assert public['passed']
assert sha(PUBLIC)==public['adapter_sha256']
for name,digest in public['source_sha256'].items():assert sha(R/name)==digest
base=json.loads((BASE/'build-report.json').read_text())
if base.get('build')!='7E18' or not base.get('qemu_only'):
 parser.error('base must be the QEMU-only 7E18 storage parent')
for name,digest in base['files'].items():assert sha(BASE/name)==digest
O.mkdir()
(O/'layout.c').write_text(emit_aes_layout(profile,'private_aes_layout'))
source='\n'.join(f'#define K_{k} {v:#x}u' for k,v in addresses.items())
source+='\n#define REQUIRE_KEXT_RECORD '+str(int(profile['aes_registration']['requires_kext_record']))+'\n'
template=R/'platform/native/pinephone-xnu-crypto/public_aes_bindings.c.in'
source+=template.read_text();(O/'bindings.c').write_text(source)
(O/'entry.S').write_text('''.syntax unified
.thumb
.section .text.start,"ax"
.global private_aes_entry
.thumb_func
private_aes_entry:
 push {r4,r9,lr}
 mov r4,sp
 bic r12,r4,#7
 mov sp,r12
 ldr r12,=0xc0810001
 blx r12
 bl private_aes_start
 mov sp,r4
 pop {r4,r9,pc}
.global private_aes_worker_entry
.thumb_func
private_aes_worker_entry:
 push {r4,r9,lr}
 mov r4,sp
 bic r12,r4,#7
 mov sp,r12
 bl private_aes_worker
 mov sp,r4
 pop {r4,r9,pc}
''')
(O/'module.ld').write_text('''SECTIONS { . = 0xc0820000;
 .text : { KEEP(*(.text.start)) *(.text*) *(.rodata*) }
 .data : { *(.data*) } .bss : { *(.bss*) *(COMMON) }
 . = ALIGN(4); module_end = .;
 /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
} ASSERT(module_end <= 0xc0830000, "AES module overflow")
''')
flags=['--target=armv8a-none-eabi','-mcpu=cortex-a53','-mthumb','-mfloat-abi=soft','-mfpu=none','-ffixed-r9','-O2','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-Wall','-Wextra','-Werror','-I'+str(R/'platform/native/pinephone-xnu-crypto')]
objects=[];commands=[]
def run(argv):
 argv=list(map(str,argv));commands.append(argv);return subprocess.check_output(argv,text=True,stderr=subprocess.STDOUT)
for name in ('bindings.c','entry.S','layout.c'):
 obj=O/(name+'.o');run(['clang',*flags,'-c',O/name,'-o',obj]);objects.append(obj)
elf=O/'aes.elf';run(['ld.lld','-T',O/'module.ld','--entry=private_aes_entry',PUBLIC,*objects,'-o',elf])
assert not run(['llvm-nm','-u',elf]).strip()
symbols={w[2]:int(w[0],16) for l in run(['llvm-nm','-an',elf]).splitlines() if len(w:=l.split())==3}
run(['llvm-objcopy','-O','binary',elf,O/'aes.raw'])
raw=(O/'aes.raw').read_bytes();assert len(raw)<=65536
(O/'aes.bin').write_bytes(raw.ljust(65536,b'\0'))
kernel=bytearray((BASE/'kernel.bin').read_bytes());off=0x175b38
assert kernel[off:off+8]==bytes.fromhex('004b1847')+struct.pack('<I',0xc0810001)
kernel[off:off+8]=bytes.fromhex('004b1847')+struct.pack('<I',symbols['private_aes_entry']|1)
(O/'kernel.bin').write_bytes(kernel)
tree=(BASE/'device-tree.bin').read_bytes()
# These archive placeholders advertise absent Apple-fused capabilities. The
# original root-prefix and platform callback remain present and unchanged.
for name in ('uid-aes-key','gid-aes-key'):
 tree=remove_apple_property_bytes(tree,('device-tree','chosen'),name)
(O/'device-tree.bin').write_bytes(tree)
args=bytearray((BASE/'bootargs.bin').read_bytes());assert struct.unpack_from('<I',args,0x10)[0]==0x50820000
struct.pack_into('<I',args,0x10,0x50830000);struct.pack_into('<I',args,0x34,len(tree));(O/'bootargs.bin').write_bytes(args)
for name in ('module.bin','storage.bin'):shutil.copyfile(BASE/name,O/name)
report=dict(build='7E18',physical_executed=False,qemu_only=True,ppmr_diagnostic_only=True,storage_writes_enabled=False,root_card=base['root_card'],root_card_sha256=base['root_card_sha256'],parent_report_sha256=sha(BASE/'build-report.json'),crypto_report_sha256=sha(crypto_build/'report.json'),kernel_input_sha256=sha(K),binding_table_sha256=sha(TABLE),template_sha256=sha(template),source_sha256=public['source_sha256'],symbols={k:hex(v) for k,v in symbols.items()},module_end=hex(symbols['module_end']),commands=commands,files={name:sha(O/name) for name in ('kernel.bin','bootargs.bin','storage.bin','module.bin','aes.bin','device-tree.bin')})
(O/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps({k:v for k,v in report.items() if k not in ('source_sha256','symbols','commands')},indent=2))
