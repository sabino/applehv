"""Build the exact 7E18 early port from locally extracted private inputs."""
from pathlib import Path
import argparse,hashlib,json,struct,subprocess,sys
R=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(R))
from applehv.device_tree import parse_apple_tree,replace_apple_property_bytes,cpu_frequencies,remove_apple_subtree_bytes,remove_apple_property_bytes
from applehv.firmware import inspect_macho
from applehv.kernel_entry import CONTRACTS
from scripts.run_pinephone_kernel_entry import stage_segments
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--phase',choices=('console1','timer1','timer2','timer3','timer4','timer5','timer6'),required=True)
for option in ('kernel','tree','bootargs','out'):
    parser.add_argument('--'+option,type=Path,required=True)
opts=parser.parse_args();phase=opts.phase
K=opts.kernel.resolve();T=opts.tree.resolve()
bootargs_source=opts.bootargs.resolve();O=opts.out.resolve()
work_root=(R/'work').resolve()
if not all(p.is_relative_to(work_root) for p in (K,T,bootargs_source,O)):
    parser.error('all inputs and output must be beneath ignored work/')
if O.exists():
    parser.error('output directory already exists')
O.mkdir()
sha=lambda b:hashlib.sha256(b).hexdigest()
assert sha(K.read_bytes())==CONTRACTS['7E18'].kernel_sha256
assert sha(T.read_bytes())=='e7d96f79f886a71cf92b3eefa57a666edd3da955e767ee1ade68310343717aaf'
def read_nlist(binary):
    if len(binary)<28 or struct.unpack_from('<I',binary)[0]!=0xfeedface:
        raise ValueError('expected a 32-bit little-endian Mach-O kernel')
    count,size=struct.unpack_from('<II',binary,16)
    if count>65536 or size>16*1024*1024 or 28+size>len(binary):
        raise ValueError('invalid Mach-O load commands')
    cursor=28;symtab=None
    for _ in range(count):
        if cursor+8>28+size: raise ValueError('truncated load command')
        command,length=struct.unpack_from('<II',binary,cursor)
        if length<8 or cursor+length>28+size: raise ValueError('invalid load command')
        if command==2:
            if length<24 or symtab is not None: raise ValueError('invalid symbol command')
            symtab=struct.unpack_from('<4I',binary,cursor+8)
        cursor+=length
    if cursor!=28+size or symtab is None: raise ValueError('missing symbol table')
    symoff,nsyms,stroff,strsize=symtab
    if nsyms>1000000 or strsize>64*1024*1024 or \
            symoff+12*nsyms>len(binary) or stroff+strsize>len(binary):
        raise ValueError('symbol table exceeds kernel')
    wanted={'_ml_io_map','_ml_init_timebase','_cpu_signal_handler','_fleh_dec',
            '_switch_to_serial_console','_pmap_map_bd','_clock_initialize_calendar',
            '_panic','_IOLog','_serial_init','_uart_putc','_uart_getc',
            '_pe_arm_init_interrupts','_cons_ops','_IOKitInitializeTime',
            '_PEGetGMTTimeOfDay'}
    result=[]
    for index in range(nsyms):
        string,kind,section,description,address=struct.unpack_from(
            '<IBBHI',binary,symoff+index*12)
        if not string: continue
        if string>=strsize: raise ValueError('symbol name outside string table')
        end=binary.find(b'\0',stroff+string,stroff+strsize)
        if end<0: raise ValueError('unterminated symbol name')
        name=binary[stroff+string:end].decode('utf-8')
        if name in wanted:
            result.append(dict(name=name,va=address,type=kind,desc=description,sect=section))
    if {item['name'] for item in result}!=wanted:
        raise ValueError('missing exact-build kernel symbols')
    return result
nlist=read_nlist(K.read_bytes())
def sym(name):
    matches=[s for s in nlist if s['name']==name]
    assert len(matches)==1,name
    s=matches[0];return s['va']|bool(s['desc']&8)
bindings={'xnu_io_map':sym('_ml_io_map'),'xnu_timebase_init':sym('_ml_init_timebase'),'xnu_cpu_signal_handler':sym('_cpu_signal_handler'),'xnu_decrementer_entry':sym('_fleh_dec'),'xnu_serial_select':sym('_switch_to_serial_console')}
bindings.update(xnu_map_device=sym('_pmap_map_bd'),xnu_calendar_init=sym('_clock_initialize_calendar'),xnu_panic=sym('_panic'),xnu_log=sym('_IOLog'))
(O/'bindings.c').write_text('''#include <stdint.h>
#include "early_uart.h"
extern uintptr_t xnu_io_map(uintptr_t,uintptr_t);
extern uintptr_t xnu_map_device(uintptr_t,uintptr_t,uintptr_t,uint32_t);
extern void xnu_calendar_init(void);
extern void xnu_panic(const char *,...);
extern int xnu_log(const char *,...);
extern uint32_t a64_xnu_rtc_get_seconds(void);
extern void a64_xnu_rtc_bootstrap(uintptr_t (*)(uintptr_t,uintptr_t),
 uintptr_t (*)(uintptr_t,uintptr_t,uintptr_t,uint32_t),void (*)(void),
 void (*)(const char *,...),int (*)(const char *,...));
void native_calendar_init(void) { a64_xnu_rtc_bootstrap(xnu_io_map,xnu_map_device,xnu_calendar_init,xnu_panic,xnu_log); }
uint32_t native_gettime(void) { return a64_xnu_rtc_get_seconds(); }
extern int xnu_serial_select(void);
extern void xnu_timebase_init(void *,const uintptr_t[4],uintptr_t,uint32_t);
extern uint32_t a53_xnu_ns_timer_init(void *,uintptr_t (*)(uintptr_t,uintptr_t),
    void (*)(void *,const uintptr_t[4],uintptr_t,uint32_t));
AhvEarlyUart native_uart;
int native_serial_init(void) { return ahv_early_uart_init(&native_uart,xnu_io_map); }
void native_uart_putc(int c) { (void)ahv_early_uart_putc(&native_uart,(uint8_t)c,1000000); }
int native_uart_getc(void) { return ahv_early_uart_getc(&native_uart); }
void native_console_putc(uint32_t unit,uint32_t line,int c) { (void)unit; (void)line; native_uart_putc(c); }
int native_timer_init(void *cpu) { (void)xnu_serial_select(); return a53_xnu_ns_timer_init(cpu,xnu_io_map,xnu_timebase_init); }
''')
(O/'module.ld').write_text('\n'.join(f'{n} = {v:#x};' for n,v in bindings.items())+'''
SECTIONS {
 . = 0xc0800000;
 .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) }
 .bss : { *(.bss*) *(COMMON) }
 . = ALIGN(4); module_end = .;
 /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
}
ASSERT(module_end < 0xc0810000, "module overflow")
''')
S=R/'platform/native'
sources=[O/'bindings.c',S/'pinephone-xnu-console/early_uart.c',S/'pinephone-xnu-a53-timer/timer-ns.c',S/'pinephone-xnu-a53-timer/timebase.S',S/'pinephone-xnu-a53-timer/timebase-ns.S']
sources += [S/'pinephone-xnu-a64-rtc/rtc.c',S/'pinephone-xnu-a64-rtc/adapter.c']
commands=[]
def run(args):
    args=list(map(str,args));commands.append(args)
    return subprocess.check_output(args,cwd=O,stderr=subprocess.STDOUT,text=True)
objects=[]
for p in sources:
    obj=O/(p.name+'.o');objects.append(obj)
    run(['clang','--target=armv8a-none-eabi','-mcpu=cortex-a53','-mfloat-abi=soft','-mfpu=none','-ffixed-r9','-marm' if p.suffix=='.S' else '-mthumb','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-O2','-Wall','-Wextra','-Werror','-I',S/'pinephone-xnu-console','-c',p,'-o',obj])
run(['ld.lld','-T',O/'module.ld','-o',O/'module.elf',*objects])
assert not run(['llvm-nm','-u',O/'module.elf']).strip()
symbols={w[2]:int(w[0],16) for l in run(['llvm-nm',O/'module.elf']).splitlines() if len(w:=l.split())==3}
run(['llvm-objcopy','-O','binary',O/'module.elf',O/'module.raw'])
module=(O/'module.raw').read_bytes()
assert len(module)<=0x10000 and symbols['module_end']<=0xc0810000
(O/'module.bin').write_bytes(module+bytes(0x10000-len(module)))
kernel=bytearray(stage_segments(K.read_bytes(),inspect_macho(K)['commands'],CONTRACTS['7E18']))
changes=[]
def change(va,replacement,label,expected_sha256=None):
    off=va-0xc0000000
    assert off>=0 and off+len(replacement)<=len(kernel)
    original=bytes(kernel[off:off+len(replacement)])
    if expected_sha256 is not None:assert sha(original)==expected_sha256,label
    kernel[off:off+len(replacement)]=replacement
    changes.append(dict(label=label,address=hex(va),length=len(replacement),original_sha256=sha(original),replacement_sha256=sha(replacement)))
change(0xc0209938,struct.pack('<I',0xe3a03000),'omit unavailable ARM1176 PPMR capture; reset path untested','ec2f2dbf1653943c4886ff1b7785cf656bf642ca428ba77c8333c0c50d1d3ea2')
for name,target in [('_serial_init','native_serial_init'),('_uart_putc','native_uart_putc'),('_uart_getc','native_uart_getc')]:
    assert not sym(name)&1
    change(sym(name),struct.pack('<II',0xe51ff004,symbols[target]|1),'A64 '+name)
if phase != 'console1':
    assert sym('_pe_arm_init_interrupts')&1
    change(sym('_pe_arm_init_interrupts')&~1,bytes.fromhex('004b1847')+struct.pack('<I',symbols['native_timer_init']|1),'A53 nonsecure physical timer and A64 GIC')
if phase in ('timer3','timer4','timer5','timer6'):
    for offset in (0,8):
        change(sym('_cons_ops')+offset,struct.pack('<I',symbols['native_console_putc']|1),'headless console output uses original A64 UART backend')
if phase=='timer6':
    for name,target in [('_IOKitInitializeTime','native_calendar_init'),('_PEGetGMTTimeOfDay','native_gettime')]:
        assert sym(name)&1 and (sym(name)&~1)%4==0
        change(sym(name)&~1,bytes.fromhex('004b1847')+struct.pack('<I',symbols[target]|1),'native read-only A64 RTC '+name)
(O/'kernel.bin').write_bytes(kernel)
args=bytearray(bootargs_source.read_bytes())
# Reserve the separately loaded adapter before the kernel allocates page tables.
struct.pack_into('<I',args,0x10,0x50810000)
tree=T.read_bytes()
for name in ['timebase-frequency','fixed-frequency']:
    tree=replace_apple_property_bytes(tree,('device-tree','cpus','cpu0'),name,struct.pack('<I',24000000))
if phase=='timer2':
    tree=remove_apple_subtree_bytes(tree,('device-tree','arm-io','power'))
    for reg in (bytes.fromhex('0000a00000100000'),bytes.fromhex('0000f00000100000')):
        tree=remove_apple_subtree_bytes(tree,('device-tree','arm-io','flash-controller0'),('reg',reg))
if phase in ('timer3','timer4','timer5','timer6'):
    arm_io=next(n for n in parse_apple_tree(tree).children if n.property('name')==b'arm-io\0')
    for child in arm_io.children:
        name=child.property('name').split(b'\0')[0].decode()
        if name!='uart0':
            tree=remove_apple_subtree_bytes(tree,('device-tree','arm-io',name),('reg',child.property('reg')))
    for name in ('buttons','dock','charger'):
        tree=remove_apple_subtree_bytes(tree,('device-tree',name))
if phase in ('timer4','timer5','timer6'):
    for name in ('interrupts','interrupt-parent'):
        tree=remove_apple_property_bytes(tree,('device-tree','arm-io','uart0'),name)
if phase in ('timer5','timer6'):
    for name in ('interrupts','interrupt-parent'):
        tree=remove_apple_property_bytes(tree,('device-tree','cpus','cpu0'),name)
struct.pack_into('<I',args,0x34,len(tree))
(O/'bootargs.bin').write_bytes(args)
(O/'device-tree.bin').write_bytes(tree)
report=dict(build='7E18',phase=phase,immutable_kernel_sha256=sha(K.read_bytes()),immutable_tree_sha256=sha(T.read_bytes()),kernel_staged_sha256=sha(kernel),changes=changes,bindings={k:hex(v) for k,v in bindings.items()},symbols={k:hex(v) for k,v in symbols.items()},source_sha256={str(p.relative_to(R)):sha(p.read_bytes()) for p in sources},module_sha256=sha((O/'module.bin').read_bytes()),module_physical=hex(0x50800000),table_physical=hex(0x50810000),cpu_frequencies=cpu_frequencies(parse_apple_tree(tree)),clock_limit='Only counter and fixed oscillator populated; other archived frequency placeholders retained, no claimed TCG CPU rate.',storage_attached=False,physical_executed=False,commands=commands)
(O/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps({k:v for k,v in report.items() if k not in ('symbols','commands','source_sha256','changes')},indent=2))
