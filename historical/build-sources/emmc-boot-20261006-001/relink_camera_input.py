"""Verify the accepted input rebuild, then retarget its two original camera calls."""
from pathlib import Path
import hashlib,json,subprocess
R=Path.cwd();D=R/'work/emmc-boot-20261006-001';B=R/'work/owner-feedback-20261005-001/input1';C=D/'camera-cleanup3';P=D/'input-camera-cleanup1';assert not P.exists();P.mkdir()
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
old=json.loads((B/'report.json').read_text());new=json.loads((C/'report.json').read_text());assert old['module_payload_sha256']=='03942b0c7e752f811b5b6ce1c9506e2db205ea0323693bd63c1462d97660934e';assert sha(B/'native_buttons.bin')==old['module_payload_sha256']
assert sha(B/'native_abi.h')==old['binding_header_sha256']
S=R/'platform/native/pinephone-xnu-input'
for name,h in old['adapter_source_sha256'].items():assert sha(S/name)==h,name
commands=[]
def run(cmd):
 cmd=list(map(str,cmd));commands.append(cmd);v=subprocess.check_output(cmd,stderr=subprocess.STDOUT);(P/'commands.json').write_text(json.dumps(commands,indent=2)+'\n');return v
names=['native_start','native_buttons','physical_buttons','buttons','twi0_probe','gt917s_config','touch_spi_observe','native_spi','z2_spi','goodix','mt44','touch_bridge','touch_mem','axp803_battery','battery_native','usb_input','native_shutdown','poweroff','native_halt']
flags=['clang','--target=armv8a-none-eabi','-mcpu=cortex-a53','-marm','-Os','-ffreestanding','-fno-builtin','-fno-pic','-mfloat-abi=soft','-fno-stack-protector','-fno-unwind-tables','-fno-exceptions','-ffixed-r9','-include',B/'native_abi.h','-DAHV_NATIVE_BATTERY=1','-DAHV_USB_INPUT_SOURCE_MA=900','-DAHV_CAMERA_GATE0=1','-DAHV_TOUCH_GATE0=1','-DAHV_TOUCH_RESPONDER=1','-DAHV_TOUCH_DELIVERY=1']
def relink(stem,probe,shutdown):
 obj=P/(stem+'.o');run([*flags,f'-DAHV_CAMERA_PROBE_VA={int(probe,16)}',f'-DAHV_CAMERA_SHUTDOWN_VA={int(shutdown,16)}','-c',S/'native_buttons.c','-o',obj]);elf=P/(stem+'.elf');binary=P/(stem+'.bin');objects=[obj if n=='native_buttons' else B/(n+'.o') for n in names]
 run(['ld.lld','-T',B/'input.ld','--entry=ahv_native_button_start',*objects,'-o',elf]);assert not run(['llvm-nm','-u',elf]).strip();run(['llvm-objcopy','-O','binary',elf,binary]);return binary,run(['llvm-nm','-an',elf]).decode()
before,symbols1=relink('accepted','0xc085315c','0xc085307c');assert sha(before)==old['module_payload_sha256'],'accepted input rebuild drifted'
after,symbols2=relink('input',new['entry'],new['shutdown_entry']);assert symbols1==symbols2,'input entry addresses shifted';x=before.read_bytes();y=after.read_bytes();changes=[i for i in range(0,len(x),4) if x[i:i+4]!=y[i:i+4]];assert len(x)==len(y)==27304 and len(changes)==2,changes
# Only MOVW immediate words change; retain destination and all opcode bits.
for at in changes:
 a=int.from_bytes(x[at:at+4],'little');b=int.from_bytes(y[at:at+4],'little');assert a&0xfff00000==b&0xfff00000==0xe3000000 and a&0xfff0f000==b&0xfff0f000,(at,hex(a),hex(b))
r={'passed':True,'old_rebuild_byte_identical':True,'entry_addresses_unchanged':True,'changed_instruction_words':changes,'input_sha256':sha(after),'camera_entry':new['entry'],'camera_shutdown_entry':new['shutdown_entry'],'camera_report_sha256':sha(C/'report.json'),'camera_bytes':new['bytes'],'old_input_report_sha256':sha(B/'report.json'),'apple_userland_text_changes':0,'device_access':False};(P/'report.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2))
