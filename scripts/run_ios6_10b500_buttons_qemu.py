#!/usr/bin/env python3
"""Bounded diskless original TWO virtual-input Buttons frontend; no physical IRQ."""
import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import socket
import tempfile
import time
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv import ios6_10b500_buttons as buttons  # noqa: E402
from applehv import ios6_10b500_pmgr as pmgr  # noqa: E402
from applehv import ios6_10b500_qemu as base  # noqa: E402


def build(out):
    out = Path(out).resolve()
    if (ROOT / 'work').resolve() not in out.parents:
        raise ValueError('Build outputs must remain under ignored work/')
    if shutil.disk_usage(ROOT).free <= base.FREE_SPACE_MINIMUM:
        raise ValueError('Less than 100 GB free')
    out.mkdir(parents=True, exist_ok=False)
    native = ROOT / 'platform/native/ios6-10b500-buttons'
    sources = [native / name for name in ('entry.S', 'frontend.c', 'native.c')]
    receipt = {'schema_version': 1, 'source_sha256': {
        str(p.relative_to(ROOT)): base.sha256(p.read_bytes()) for p in
        [*sources, native / 'frontend.h', ROOT / 'applehv/ios6_10b500_buttons.py',
         Path(__file__)]}, 'commands': [], 'physical_executed': False,
        'storage_attached': False, 'hardware_management_admitted': []}

    def execute(argv):
        receipt['commands'].append(list(map(str, argv)))
        subprocess.run(argv, check=True, capture_output=True, text=True)

    try:
        tools = {name: shutil.which(name) for name in
                 ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy')}
        if not all(tools.values()):
            raise ValueError('clang/lld/llvm-nm/llvm-objcopy are required')
        linker = ''.join(f'{k} = {v:#x};\n' for k, v in buttons.BINDINGS.items())
        linker += (f'SECTIONS {{ . = {buttons.CODE_VIRTUAL:#x};\n'
                   '.text : SUBALIGN(4) { FILL(0x00de00de); KEEP(*(.text.buttons_entry))\n'
                   '*(.text.ios6_buttons_enable) *(.text.ios6_buttons_start)\n'
                   '*(.text.destruct) *(.text.delete_owner) *(.text.free_owner) *(.text.stop)\n'
                   '*(.text.open_owner) *(.text.close_owner) *(.text.workloop) *(.text.power)\n'
                   '*(.text.read_state) *(.text.fatal)\n'
                   '. = 0x8078971c; SHORT(0xde00); . = 0x80789720;\n'
                   '*(.text.snapshot) *(.text.poll_after)\n'
                   '. = 0x8078977c; SHORT(0xde00); . = 0x80789780;\n'
                   '*(.text*)\n'
                   '. = 0x807899e8; SHORT(0xde00); . = 0x807899ec;\n'
                   '*(.rodata*) . = ALIGN(4); }\n'
                   '. = ALIGN(4); buttons_text_end = .;\n'
                   f'. = {buttons.DATA_VIRTUAL:#x};\n'
                   '.data : { *(.data*) }\n.bss : { *(.bss*) *(COMMON) }\n'
                   '. = ALIGN(4); buttons_data_end = .;\n'
                   '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) } }\n'
                   f'ASSERT(buttons_text_end <= {buttons.CODE_VIRTUAL + buttons.CODE_BYTES:#x}, '
                   '"Buttons executable footprint overflow")\n'
                   f'ASSERT(buttons_data_end <= {buttons.DATA_LIMIT:#x}, '
                   '"Buttons data reserve overflow")\n')
        (out / 'buttons.ld').write_text(linker)
        objects = []
        for source in sources:
            obj = out / (source.name + '.o')
            objects.append(obj)
            execute([tools['clang'], '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                     '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-mthumb',
                     '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                     '-fno-pic', '-ffunction-sections', '-fdata-sections', '-flto',
                     '-Oz', '-Wall', '-Wextra', '-Werror', '-c', str(source), '-o', str(obj)])
        execute([tools['ld.lld'], '--gc-sections', '-T', str(out / 'buttons.ld'),
                 '-Map', str(out / 'buttons.map'), '-o', str(out / 'buttons.elf'),
                 *map(str, objects)])
        undefined = subprocess.check_output([tools['llvm-nm'], '-u', out / 'buttons.elf'], text=True)
        if undefined.strip():
            raise ValueError('Unresolved Buttons symbols')
        symbol_text = subprocess.check_output([tools['llvm-nm'], out / 'buttons.elf'], text=True)
        symbols = {w[2]: int(w[0], 16) for line in symbol_text.splitlines()
                   if len(w := line.split()) == 3}
        for name in buttons.NATIVE_FUNCTIONS:
            if not buttons.CODE_VIRTUAL <= (symbols.get(name, 0) & ~1) < symbols['buttons_text_end']:
                raise ValueError('Missing or unbounded Buttons method: ' + name)
        if symbols.get('ctx') != buttons.DATA_VIRTUAL:
            raise ValueError('Incorrect Buttons context placement')
        execute([tools['llvm-objcopy'], '-O', 'binary', str(out / 'buttons.elf'),
                 str(out / 'buttons.raw')])
        code = (out / 'buttons.raw').read_bytes()
        if len(code) > buttons.CODE_BYTES:
            raise ValueError('Buttons raw output overflow')
        for entry in buttons.PMGR_DORMANT_ENTRIES:
            off=entry-buttons.CODE_VIRTUAL
            if off<len(code) and code[off:off+2]!=bytes.fromhex('00de'):
                raise ValueError('Dormant PMGR entry is no longer fail-closed UDF')
        relocations=subprocess.check_output([shutil.which('llvm-readelf'),'-r',out/'buttons.elf'],text=True)
        if 'There are no relocations' not in relocations:
            raise ValueError('Unresolved Buttons relocation')
        receipt.update(literal_pools_and_readonly_included=True,
                       dormant_original_pmgr_entries_preserved=[hex(e) for e in buttons.PMGR_DORMANT_ENTRIES],
                       data_start=hex(buttons.DATA_VIRTUAL),data_end=hex(symbols['buttons_data_end']),
                       no_undefined_symbols=True,no_relocations=True,new_memory_permissions=False,
                       virtual_inputs=['P','H'],physical_irq=False,
                       mmio_mapping_lifetime='kernel lifetime; no unmap binding admitted',
                       symbols={k: hex(v) for k, v in symbols.items()},
                       code_bytes=len(code), code_sha256=base.sha256(code),
                       elf_sha256=base.sha256((out / 'buttons.elf').read_bytes()))
        return code, symbols, receipt
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        receipt.update(error=str(error), tool_stderr=getattr(error, 'stderr', None))
        raise
    finally:
        (out / 'build-receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')


def run(qemu, kernel, tree, dtb, out, timeout=20):
    if not 0 < timeout <= 60:
        raise ValueError('Buttons trial must be bounded to at most 60 seconds')
    out=Path(out).resolve()
    code,symbols,receipt=build(out.with_name(out.name+'-buttons-build'))
    spec=importlib.util.spec_from_file_location('_buttons_pmgr_runner', ROOT/'scripts/run_ios6_10b500_pmgr_qemu.py')
    runner=importlib.util.module_from_spec(spec);spec.loader.exec_module(runner)
    original=pmgr.stage_adapter
    def compose(staged, pmgr_symbols, pmgr_code):
        if (len(pmgr_code)!=buttons.PMGR_CODE_BYTES or
            base.sha256(pmgr_code)!=buttons.PMGR_CODE_SHA256 or
            pmgr_symbols.get('pmgr_text_end',0)>buttons.CODE_VIRTUAL or
            pmgr_symbols.get('pmgr_data_end',0)>buttons.DATA_VIRTUAL):
            raise ValueError('Accepted PMGR payload/data changed or overlaps Buttons')
        result,changes=original(staged,pmgr_symbols,pmgr_code)
        result,new=buttons.stage_adapter(result,symbols,code)
        return result,changes+new
    pmgr.stage_adapter=compose
    try: report=runner.run(qemu,kernel,tree,dtb,out,timeout)
    finally: pmgr.stage_adapter=original
    uart=(out/'uart0.txt').read_text(errors='replace')
    report.update(buttons_build=receipt,virtual_inputs=['P','H'],physical_button_irq=False,
       buttons_prepared='AHV virtual Buttons TWO P/H prepared' in uart,
       virtual_hid_lines=[line for line in uart.splitlines() if 'AHV virtual Buttons HID' in line],
       buttons_stock_open_observed=False,stock_hid_client_delivery_proven=False)
    (out/'buttons-report.json').write_text(json.dumps(report,indent=2)+'\n')
    return report

def run_stimulus(profile, out, timeout=20):
    """Repeat only the already guarded diskless profile, with actual QOM inputs."""
    profile=Path(profile).resolve(strict=True);out=Path(out).resolve()
    if (ROOT/'work').resolve() not in profile.parents or (ROOT/'work').resolve() not in out.parents:
        raise ValueError('Profile and output must remain in ignored work/')
    if not 0<timeout<=60 or shutil.disk_usage(ROOT).free<=base.FREE_SPACE_MINIMUM:
        raise ValueError('Invalid bounded trial/free space')
    previous=json.loads((profile/'buttons-report.json').read_text())
    if previous.get('storage_attached') is not False or previous.get('network_attached') is not False:
        raise ValueError('Only diskless isolated profile can be stimulated')
    candidates=[a for a in previous['commands'] if 'qemu-system' in str(a[0])]
    if len(candidates)!=1:raise ValueError('Exactly one pinned QEMU command required')
    argv=list(candidates[0])
    if base.sha256(Path(argv[0]).read_bytes())!=previous['input_sha256']['qemu']:
        raise ValueError('Pinned QEMU binary changed')
    assets={name:base.sha256((profile/name).read_bytes()) for name in
        ('kernel-memory.bin','device-tree.bin','bootargs.bin','module.bin','Image')}
    if assets['kernel-memory.bin']!=previous['staged_kernel_sha256']:
        raise ValueError('Prepared kernel changed')
    if any(arg in argv for arg in ('-drive','-blockdev','-netdev','-usbdevice')):
        raise ValueError('Unreviewed backend forbidden')
    out.mkdir(parents=True,exist_ok=False)
    report={'schema_version':1,'kind':'ACTUAL_QEMU_TWO_INPUT_STIMULUS',
        'source_profile':str(profile.relative_to(ROOT)),'assets_sha256':assets,
        'physical_executed':False,'storage_attached':False,'network_attached':False,
        'stimuli':[],'virtual_hid_lines':[],'stop_reason':'time_bound'}
    qindex=argv.index('-qmp');del argv[qindex:qindex+2]
    argv[argv.index('-D')+1]=str(out/'qemu.log')
    # The existing UART adapter remains on serial port1.
    serials=[i for i,a in enumerate(argv) if a=='-serial']
    argv[serials[1]+1]='file:'+str(out/'uart0.txt')
    with tempfile.TemporaryDirectory(prefix='ahv-buttons-') as temporary:
        sockpath=Path(temporary)/'qmp.sock';argv+=['-qmp',f'unix:{sockpath},server=on,wait=off']
        report['command']=argv
        with (out/'stdout.txt').open('wb') as stdout,(out/'stderr.txt').open('wb') as stderr:
            process=subprocess.Popen(argv,cwd=out,stdout=stdout,stderr=stderr)
            connection=None
            try:
                deadline=time.monotonic()+timeout
                while not sockpath.exists():
                    if process.poll() is not None or time.monotonic()>=deadline:raise RuntimeError('QEMU QMP launch failed')
                    time.sleep(.01)
                connection=socket.socket(socket.AF_UNIX);connection.settimeout(3);connection.connect(str(sockpath))
                stream=connection.makefile('rwb',buffering=0);stream.readline()
                def qmp(command,args=None):
                    payload={'execute':command}
                    if args is not None:payload['arguments']=args
                    stream.write((json.dumps(payload)+'\n').encode())
                    while True:
                        response=json.loads(stream.readline())
                        if 'return' in response:return response['return']
                        if 'error' in response:raise RuntimeError(str(response['error']))
                qmp('qmp_capabilities');start=time.monotonic();phase=0;offset=0
                wanted=[(1,'input=0 down=1 state=1'),(0,'input=0 down=0 state=0'),
                        (2,'input=1 down=1 state=2'),(0,'input=1 down=0 state=0')]
                while time.monotonic()<deadline and process.poll() is None:
                    uart=(out/'uart0.txt').read_text(errors='replace') if (out/'uart0.txt').exists() else ''
                    if phase==0 and 'AHV virtual Buttons TWO P/H prepared' in uart:
                        offset=len(uart);phase=1
                        qmp('qom-set',{'path':'/machine','property':'button-mask','value':wanted[0][0]})
                        report['stimuli'].append({'mask':wanted[0][0],'seconds':time.monotonic()-start,
                            'qom_readback':qmp('qom-get',{'path':'/machine','property':'button-mask'})})
                    elif 1<=phase<=4 and wanted[phase-1][1] in uart[offset:]:
                        report['stimuli'][-1]['stock_hid_update_return_observed']=True
                        report['stimuli'][-1]['matched']=wanted[phase-1][1]
                        offset=len(uart)
                        if phase==4:
                            report['stop_reason']='four_actual_stimuli_observed';break
                        qmp('qom-set',{'path':'/machine','property':'button-mask','value':wanted[phase][0]})
                        report['stimuli'].append({'mask':wanted[phase][0],'seconds':time.monotonic()-start,
                            'qom_readback':qmp('qom-get',{'path':'/machine','property':'button-mask'})})
                        phase+=1
                    if 'panic(cpu' in uart:report['stop_reason']='stock_panic';break
                    trace=out/'qemu.log'
                    if trace.exists() and trace.stat().st_size>base.TRACE_LIMIT:
                        report['stop_reason']='trace_bound';break
                    time.sleep(.005)
            except (OSError,ValueError,RuntimeError) as error:
                report['error']=str(error);report['stop_reason']='host_error'
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:process.wait(timeout=3)
                    except subprocess.TimeoutExpired:process.kill();process.wait()
                if connection:connection.close()
    uart=(out/'uart0.txt').read_text(errors='replace') if (out/'uart0.txt').exists() else ''
    report['virtual_hid_lines']=[line for line in uart.splitlines() if 'AHV virtual Buttons HID' in line]
    report['stock_panics']=[line for line in uart.splitlines() if 'panic(cpu' in line]
    report['four_press_release_stimuli_observed']=len(report['stimuli'])==4 and all(
        e.get('stock_hid_update_return_observed') and e['qom_readback']==e['mask'] for e in report['stimuli'])
    report['stock_hid_client_delivery_proven']=False
    report['source_assets_unchanged']=all(base.sha256((profile/n).read_bytes())==h for n,h in assets.items())
    report['output_sha256']={n:base.sha256((out/n).read_bytes()) for n in
        ('uart0.txt','stderr.txt','qemu.log') if (out/n).exists()}
    (out/'stimulus-report.json').write_text(json.dumps(report,indent=2)+'\n')
    return report

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('qemu','kernel','tree','dtb','out'):
        parser.add_argument('--'+name,type=Path,required=name=='out')
    parser.add_argument('--timeout',type=float,default=20)
    parser.add_argument('--build-only',action='store_true')
    parser.add_argument('--stimulate-profile',type=Path);args=parser.parse_args()
    if args.stimulate_profile: result=run_stimulus(args.stimulate_profile,args.out,args.timeout)
    elif args.build_only: _,_,result=build(args.out)
    else:
        if not all((args.qemu,args.kernel,args.tree,args.dtb)):parser.error('qemu/kernel/tree/dtb required')
        result=run(args.qemu,args.kernel,args.tree,args.dtb,args.out,args.timeout)
    print(json.dumps(result,indent=2))
