"""Private extraction of reviewed numeric facts and prefix hashes only."""
import importlib.util,json,hashlib
from pathlib import Path
spec=importlib.util.spec_from_file_location('basic',Path(__file__).with_name('bind_basic.py'))
b=importlib.util.module_from_spec(spec);spec.loader.exec_module(b)
root=b.ROOT
calls={
 '4A102':dict(ack=[0xc044b05c,0xc044b89c],short_ack=[0xc044b988],register_write=[0xc044bd14],calibrate=[0xc044deac],execute=[0xc044e89c],device_info=[0xc044bed4,0xc044bf50],report_info=[0xc044c294,0xc044c31c],report_short=[0xc044c848,0xc044c908],command_status=[0xc044d6c8],memread=[0xc044bbc0],long_ack=[0xc044ba8c],short_write=[0xc044d27c],small_result=[0xc0445190],frame_length=[0xc044b384],frame_data=[0xc044b580],raw_pio=[],data_pio=[],raw_descriptor=[],data_descriptor=[],descriptor_core=[0xc015b93b]),
 '7E18':dict(ack=[0xc0440e08,0xc04410a8],short_ack=[0xc0440d04],register_write=[0xc0440f3c],calibrate=[0xc0445774],execute=[0xc04449c8],device_info=[0xc0442208,0xc0442280],report_info=[0xc04432f0,0xc044337c],report_short=[0xc0441f78,0xc0442034],command_status=[0xc044096c],memread=[0xc0440b1c],long_ack=[0xc0440c0c],short_write=[0xc0441ad8],small_result=[0xc043ad0c],frame_length=[0xc04424ec],frame_data=[0xc04412a4],raw_pio=[0xc04454d4,0xc0445228],data_pio=[0xc0444ca4,0xc0444ffc],raw_descriptor=[0xc04454ac,0xc04451f0],data_descriptor=[0xc0444c7c,0xc0444fd4],descriptor_core=[0xc031becf])}
symbols={
 '4A102':dict(normal_interrupt=0xc014068f,create_interrupt=0xc01405b5,user_client_method=0xc0447d5c,frame_consume=0xc044546c,client_enqueue=0xc04476d4),
 '7E18':dict(normal_interrupt=0xc0189e25,create_interrupt=0xc0189e95,user_client_method=0xc043e0d4,frame_consume=0xc043c31c,client_enqueue=0xc043d684)}
targets_old=[(0xc015b7ed,'ahv_touch_spi_transfer_entry','thumb-observer'),(0xc015b971,'ahv_touch_spi_wrapper_entry','thumb-observer'),(0xc015b32f,'ahv_touch_spi_enqueue_entry','thumb-observer'),(0xc044677c,'ahv_z2_driver_setup_entry','arm-observer')]
table_path=root/'specs/guest/native-bindings.json';table=json.loads(table_path.read_text())
for build,(source,expected) in b.INPUTS.items():
 p=root/source;assert hashlib.sha256(p.read_bytes()).hexdigest()==expected
 def rec(name,address):
  r=b.record(p,name,address)
  if name.endswith('_vtable'):r['state']='data'
  return r
 def hook(addr,target,kind):return dict(original=rec(target,addr),target=target,kind=kind)
 def vh(base,slot,target):
  addr=int.from_bytes(b.read_virtual(p,base+slot,4),'little')
  return dict(address=f'0x{base+slot:08x}',original=rec(target,addr),target=target)
 old=build=='4A102'
 layouts=dict(source_offset=0x60,source_owner_offset=0xc,ready_offset=0x69,state_offset=0x68,workloop_offset=0x58,client_lock_offset=0x78,clients_offset=0x7c,client_stride=8,client_count=32,client_queue_offset=0x88,callback_slot=0x408 if old else 0x410,enable_slot=0x3d8 if old else 0x3e0,workloop_add_slot=0x68 if old else 0x60,reset_offset=0x7d8 if old else 0x7e8)
 entries=[hook(*x) for x in targets_old] if old else [hook(0xc0443c74,'ahv_z2_logical_reset','arm-replacement')]
 vhs=[]
 if not old:
  for base,slot,target in [(0xc05ae1fc,0x174,'ahv_touch_spi_controller_start'),(0xc05ae1fc,0x350,'ahv_touch_spi_check_config'),(0xc0324f60,0x358,'ahv_touch_spi_transfer_entry'),(0xc0324f60,0x368,'ahv_touch_spi_wrapper_entry'),(0xc0449f40,0x3d8,'ahv_z2_logical_setup'),(0xc0449f40,0x420,'ahv_z2_logical_supports_power'),(0xc0449f40,0x430,'ahv_z2_logical_power'),(0xc0449f40,0x4ac,'ahv_z2_logical_clock'),(0xc0449f40,0x4b0,'ahv_z2_logical_select'),(0xc0449f40,0x4b4,'ahv_z2_logical_download')]:vhs.append(vh(base,slot,target))
 logical=None if old else {n:rec(n,a) for n,a in dict(controller_vtable=0xc05ae1fc,nub_vtable=0xc0324f60,z2_vtable=0xc0449f40,publish=0xc031c6ed).items()}
 t=dict(version=1,policy='z2-metadata-native-contact-frames',symbols={n:rec(n,a) for n,a in symbols[build].items()},layout=layouts,callers={n:[dict(return_address=f'0x{a:08x}',prefix_sha256=hashlib.sha256(b.read_virtual(p,(a&~1)-8,8)).hexdigest()) for a in aa] for n,aa in calls[build].items()},transport=dict(text_begin=0xc0440000 if old else 0xc0438000,text_end=0xc0458000 if old else 0xc0446400,raw_min=0xbfe8 if old else 16,raw_max=0xbfe8 if old else 65536,minimum_acks=4 if old else 1,upper_stack_word=10,exact_payload_callers=not old),entry_hooks=entries,pointer_hooks=vhs,logical_spi=logical)
 t['personality']=dict(compatible='multi-touch,z2' if old else 'multi-touch,n82',family_id=81 if old else 82,firmware_key='Z2F51,1' if old else 'Z2F52,1')
 table['profiles'][build]['input']['touch']=t
 table['profiles'][build]['power']['shutdown_saved_register']=8 if old else 11
# Keep other authors' display/storage bindings unchanged.
table_path.write_text(json.dumps(table,indent=2)+'\n')
print('Recorded touch numeric bindings and hashes for both exact kernels')
