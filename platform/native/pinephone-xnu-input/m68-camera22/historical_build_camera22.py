from pathlib import Path
import subprocess,json,hashlib,struct,sys,shutil
H=Path(__file__).resolve().parent; R=H.parents[1];sys.path.insert(0,str(R))
from scripts.build_pinephone_uboot_bundle import legacy_script
number='22'
S=R/'platform/native/pinephone-xnu-input';out=H/('module'+number);out.mkdir(exist_ok=False)
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
flags=['--target=armv8a-none-eabi','-mcpu=cortex-a53','-marm','-mfloat-abi=soft','-mfpu=none','-ffixed-r9','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-fno-unwind-tables','-Os','-ffunction-sections','-fdata-sections','-DAHV_CAMERA_APP_BACKEND=1','-Wall','-Wextra','-Werror','-I',str(S)]
files=[S/n for n in ('camera_bridge.c','camera_still.c','camera_preview.c','camera_session.c','camera_capture.c','camera_counter.c','camera_gate0.c','camera_memory.c','usb_input.c')]+[R/'work/camera-viewfinder-20261001-001/probe10/settings.generated.c',H/'camera_native_diag22.c',H/'bindings22.c',H/'ui_replay.c'];objects=[]
for source in files:
 obj=out/(source.name+'.o');source_flags=flags+(['-Oz'] if source.name not in ('camera_preview.c','camera_still.c') else []);subprocess.run(['clang',*source_flags,'-c',source,'-o',obj],check=True);objects.append(obj)
ld=out/'module.ld';ld.write_text('SECTIONS { . = 0xc06b4000; .text : { *(.text*) *(.rodata*) *(.data*) *(.bss*) } . = ALIGN(4); camera_end = .; /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\nASSERT(camera_end <= 0xc06bc000, "camera overflow")\n')
elf=out/'camera.elf';subprocess.run(['ld.lld','--gc-sections','--undefined=ahv_camera_app_bsd_boot','-T',ld,'--entry=ahv_camera_native_probe',*objects,'-o',elf],check=True)
assert not subprocess.check_output(['llvm-nm','-u',elf]).strip()
symbols={p[2]:int(p[0],16) for line in subprocess.check_output(['llvm-nm','-an',elf],text=True).splitlines() if len(p:=line.split())==3}
binary=out/'camera.bin';subprocess.run(['llvm-objcopy','-O','binary',elf,binary],check=True)
report={'passed':True,'module_entry':hex(symbols['ahv_camera_native_probe']),'module_bytes':binary.stat().st_size,'module_sha256':sha(binary),'symbols':{n:hex(a) for n,a in symbols.items()},'source_sha256':{str(p.relative_to(R)):sha(p) for p in files+[S/'camera_bridge.h',S/'camera_still.h',S/'camera_memory.h',S/'usb_input.h',S/'camera_backend.h',H/'build_camera22.py']}}
(out/'report.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps({k:v for k,v in report.items() if k not in ('source_sha256','symbols')},indent=2))
