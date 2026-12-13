"""Build the 7E18 QEMU-only, read-only storage parent from local inputs."""
from pathlib import Path
import argparse,hashlib,json,shutil,struct,subprocess,sys
R=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(R))
from applehv.native_bindings import TABLE,select_bindings,storage_addresses,emit_storage_layout
from applehv.kernel_entry import CONTRACTS
from scripts.build_pinephone_xnu_mmc import build
parser=argparse.ArgumentParser(description=__doc__)
for name in ('base','original','root-card','out'):
 parser.add_argument('--'+name,type=Path,required=True)
args=parser.parse_args()
BASE,K,card,O=(getattr(args,name).resolve() for name in ('base','original','root_card','out'))
work_root=(R/'work').resolve()
if not all(path.is_relative_to(work_root) for path in (BASE,K,card,O)):
 parser.error('all inputs and output must be beneath ignored work/')
if O.exists(): parser.error('output directory already exists')
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
if sha(K)!=CONTRACTS['7E18'].kernel_sha256:
 parser.error('original kernel does not match exact 7E18 contract')
if not card.is_file() or not 0 < card.stat().st_size//512 <= 0xffffffff or card.stat().st_size%512:
 parser.error('root card must be a nonempty, sector-aligned regular file within 32-bit block count')
base_report=json.loads((BASE/'build-report.json').read_text())
if base_report.get('build')!='7E18' or base_report.get('phase')!='timer6':
 parser.error('base must be the 7E18 timer6 parent')
for name,digest in base_report.get('files',{}).items():
 if sha(BASE/name)!=digest: parser.error('base file hash mismatch: '+name)
if sha(BASE/'kernel.bin')!=base_report['kernel_staged_sha256']:
 parser.error('base kernel hash mismatch')
O.mkdir()
profile=select_bindings(sha(K),'7E18');addresses=storage_addresses(profile)
public=build(O/'public',quiet_transfers=False,size_optimized=True);assert public['passed'],public
(O/'layout.c').write_text(emit_storage_layout(profile,'private_layout'))
source='\n'.join(f'#define K_{k} {v:#x}u' for k,v in addresses.items())
source+='\n#define REQUIRE_KEXT_RECORD '+str(int(profile['storage_registration']['requires_kext_record']))+'\n'
source+=f'#define CARD_BLOCKS {card.stat().st_size//512}u\n#define LOGICAL_BLOCKS 1048576u\n'
template=R/'platform/native/pinephone-xnu-storage/public_storage_bindings.c.in'
source+=template.read_text();(O/'bindings.c').write_text(source)
(O/'entry.S').write_text('''.syntax unified
.thumb
.section .text.start,"ax"
.global private_storage_entry
.thumb_func
private_storage_entry:
 push {r4,r9,lr}
 mov r4,sp
 bic r12,r4,#7
 mov sp,r12
 ldr r12,=0xc0800001
 blx r12
 bl private_storage_bootstrap
 mov sp,r4
 pop {r4,r9,pc}
''')
(O/'module.ld').write_text('''SECTIONS { . = 0xc0810000;
 .text : { KEEP(*(.text.start)) *(.text*) *(.rodata*) }
 .data : { *(.data*) } .bss : { *(.bss*) *(COMMON) }
 . = ALIGN(4); module_end = .;
 /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
} ASSERT(module_end <= 0xc0820000, "storage module overflow")
''')
flags=['--target=armv8a-none-eabi','-mcpu=cortex-a53','-mthumb','-mfloat-abi=soft','-mfpu=none','-ffixed-r9','-Oz','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-Wall','-Wextra','-Werror','-I'+str(R/'platform/native/pinephone-xnu-storage')]
objects=[];commands=[]
def run(argv):
 argv=list(map(str,argv));commands.append(argv);return subprocess.check_output(argv,text=True,stderr=subprocess.STDOUT)
for name in ('bindings.c','entry.S','layout.c'):
 obj=O/(name+'.o');run(['clang',*flags,'-c',O/name,'-o',obj]);objects.append(obj)
elf=O/'storage.elf';run(['ld.lld','-T',O/'module.ld','--entry=private_storage_entry',O/'public/mmc.o',*objects,'-o',elf])
assert not run(['llvm-nm','-u',elf]).strip()
symbols={w[2]:int(w[0],16) for l in run(['llvm-nm','-an',elf]).splitlines() if len(w:=l.split())==3}
run(['llvm-objcopy','-O','binary',elf,O/'storage.raw'])
raw=(O/'storage.raw').read_bytes();assert len(raw)<=65536
(O/'storage.bin').write_bytes(raw.ljust(65536,b'\0'))
kernel=bytearray((BASE/'kernel.bin').read_bytes());off=0x175b38
assert kernel[off:off+8]==bytes.fromhex('004b1847')+struct.pack('<I',0xc0800001)
kernel[off:off+8]=bytes.fromhex('004b1847')+struct.pack('<I',symbols['private_storage_entry']|1)
(O/'kernel.bin').write_bytes(kernel)
args=bytearray((BASE/'bootargs.bin').read_bytes());assert struct.unpack_from('<I',args,0x10)[0]==0x50810000
struct.pack_into('<I',args,0x10,0x50820000);(O/'bootargs.bin').write_bytes(args)
for name in ('module.bin','device-tree.bin'):shutil.copyfile(BASE/name,O/name)
report=dict(build='7E18',physical_executed=False,qemu_only=True,ppmr_diagnostic_only=True,storage_writes_enabled=False,root_card=str(card.resolve()),root_card_sha256=sha(card),parent_report_sha256=sha(BASE/'build-report.json'),kernel_input_sha256=sha(K),binding_table_sha256=sha(TABLE),template_sha256=sha(template),source_sha256=public['source_sha256'],symbols={k:hex(v) for k,v in symbols.items()},module_end=hex(symbols['module_end']),commands=commands,files={name:sha(O/name) for name in ('kernel.bin','bootargs.bin','storage.bin','module.bin','device-tree.bin')})
(O/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps({k:v for k,v in report.items() if k not in ('source_sha256','symbols','commands')},indent=2))
