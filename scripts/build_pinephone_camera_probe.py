#!/usr/bin/env python3
"""Build original camera code with optional caller-attributed sensor settings.

The settings remain a private build input; no sensor table is bundled here.
This builder never stages or executes a module.
"""
import argparse, hashlib, json, subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'platform/native/pinephone-xnu-input'
def read_plan(path):
    plan=json.loads(Path(path).read_text())
    if not isinstance(plan,dict) or (plan.get('width'),plan.get('height')) not in ((640,480),(320,240)):
        raise ValueError('capture mode must be VGA or QVGA')
    if plan.get('format') not in ('UYVY','YUYV') or plan.get('mclk_hz') != 24000000:
        raise ValueError('capture requires packed YUV and the established 24 MHz MCLK')
    settings=plan.get('settings')
    if not isinstance(settings,list) or not 1 <= len(settings) <= 512 or not plan.get('provenance'):
        raise ValueError('bounded, attributed sensor settings required')
    for s in settings:
        if not isinstance(s,dict) or set(s) != {'register','value','mask','delay_ms'}:
            raise ValueError('invalid setting fields')
        if any(type(s[n]) is not int for n in s): raise ValueError('setting fields must be integers')
        reg,value,mask,delay=s['register'],s['value'],s['mask'],s['delay_ms']
        if not 0x3000 <= reg <= 0x5fff or reg == 0x3100 or not 0 <= value <= 255 or not 0 <= mask <= 255 or not 0 <= delay <= 500:
            raise ValueError('invalid or reset-address-changing setting')
        if reg == 0x3008 and (value != 0x42 or mask):
            raise ValueError('settings must remain in standby until CSI is armed')
    stream=plan.get('stream')
    if stream is not None:
        if (not isinstance(stream,dict) or set(stream) != {'warmup_ms','samples','period_ms'}
            or any(type(v) is not int for v in stream.values())
            or not 0 <= stream['warmup_ms'] <= 2000
            or not 1 <= stream['samples'] <= 512
            or not 50 <= stream['period_ms'] <= 1000
            or stream['samples'] * stream['period_ms'] > 60000):
            raise ValueError('invalid bounded stream sampling plan')
    preview=plan.get('diagnostic_preview',False)
    thumbnail=plan.get('diagnostic_thumbnail',False)
    if type(preview) is not bool or type(thumbnail) is not bool or ((preview or thumbnail) and (not stream or
        (plan['width'],plan['height'],plan['format']) != (640,480,'UYVY'))):
        raise ValueError('preview requires a bounded VGA UYVY stream')
    if type(plan.get('preview_rotation_degrees',90)) is not int or plan.get('preview_rotation_degrees',90) not in (90,270):
        raise ValueError('preview rotation must be 90 or 270 clockwise degrees')
    orientation=plan.get('sensor_orientation')
    if orientation is not None and (not isinstance(orientation,dict) or
        set(orientation) != {'flip','mirror'} or
        any(type(v) is not bool for v in orientation.values()) or len(settings)>510):
        raise ValueError('sensor orientation requires two boolean flip/mirror controls')
    return plan

def build(out, base, limit, plan_path=None, app_backend=False, adopt_analog=False):
    out=Path(out)
    if out.exists(): raise FileExistsError(out)
    if base & 3 or limit <= base or limit-base > 65536: raise ValueError('invalid ARM module slot')
    plan=read_plan(plan_path) if plan_path else None
    if app_backend and (not plan or (plan['width'],plan['height'],plan['format']) != (640,480,'UYVY') or
                        plan.get('diagnostic_preview') or plan.get('diagnostic_thumbnail')):
        raise ValueError('app backend requires VGA UYVY and exclusive ring ownership')
    if adopt_analog and not app_backend:
        raise ValueError('analog adoption requires the guarded camera service')
    names=('camera_gate0.c','camera_gate0.h','camera_native.c','camera_counter.c','camera_counter.h','camera_crc32.h') + (('camera_capture.c','camera_capture.h','camera_capture_internal.h') if plan else ())
    if plan and (plan.get('diagnostic_preview') or plan.get('diagnostic_thumbnail')):
        names+=('camera_preview.c','camera_preview.h')
    if plan and plan.get('diagnostic_preview'):
        names+=('camera_preview_native.c','camera_preview_native.h')
    if plan and plan.get('diagnostic_thumbnail'):
        names+=('camera_thumbnail.c','camera_thumbnail.h')
    if app_backend:
        names+=('camera_backend.h','camera_session.c','camera_session.h')
    hashes={n:hashlib.sha256((SOURCE/n).read_bytes()).hexdigest() for n in names}
    out.mkdir(parents=True)
    flags=['--target=armv8a-none-eabi','-mcpu=cortex-a53','-marm','-Os',
           '-ffreestanding','-fno-builtin','-fno-pic','-mfloat-abi=soft',
           '-fno-stack-protector','-fno-unwind-tables','-ffixed-r9',
           '-ffunction-sections','-fdata-sections',
           '-Wall','-Wextra','-Werror']
    if adopt_analog:
        flags.append('-DAHV_CAMERA_ADOPT_ANALOG_RAIL=1')
    objects=[]
    sources=[SOURCE/'camera_gate0.c',SOURCE/'camera_native.c',SOURCE/'camera_counter.c']
    if plan:
        flags.extend(['-DAHV_CAMERA_APP_BACKEND=1' if app_backend else '-DAHV_CAMERA_CAPTURE=1','-I'+str(SOURCE)])
        settings=list(plan['settings'])
        if plan.get('sensor_orientation') is not None:
            # Both sensor and ISP bits move together; preserve binning and
            # all unrelated bits. Mainline OV5640 TIMING_TC_REG20/21 mask 6.
            for reg,key in ((0x3820,'flip'),(0x3821,'mirror')):
                settings.append({'register':reg,'value':6 if plan['sensor_orientation'][key] else 0,
                                 'mask':6,'delay_ms':0})
        generated=out/'settings.generated.c'
        generated.write_text('/* Caller-supplied settings; attribution: plan.json. */\n#include "camera_capture.h"\n'
            +'const AhvSensorSetting ahv_capture_settings[] = {\n'
            +''.join('    {0x%04x,0x%02x,0x%02x,%u},\n' % (s['register'],s['value'],s['mask'],s['delay_ms']) for s in settings)
            +'};\nconst uint32_t ahv_capture_setting_count = %u;\n' % len(settings)
            +'const uint32_t ahv_capture_width = %u, ahv_capture_height = %u, ahv_capture_format = %u;\n' % (plan['width'],plan['height'],plan['format']=='UYVY'))
        stream=plan.get('stream',{'warmup_ms':0,'samples':0,'period_ms':0})
        with generated.open('a') as f:
            f.write('const uint32_t ahv_preview_rotation_turns = %u;\n' % (plan.get('preview_rotation_degrees',90)//90))
            f.write('const uint32_t ahv_stream_warmup_ms = %u, ahv_stream_samples = %u, ahv_stream_period_ms = %u;\n' % (stream['warmup_ms'],stream['samples'],stream['period_ms']))
        (out/'plan.json').write_text(json.dumps(plan,indent=2)+'\n')
        sources.extend([SOURCE/'camera_capture.c',generated])
        if app_backend:
            sources.append(SOURCE/'camera_session.c')
        if plan.get('diagnostic_preview') or plan.get('diagnostic_thumbnail'):
            sources.append(SOURCE/'camera_preview.c')
        if plan.get('diagnostic_preview'):
            flags.append('-DAHV_CAMERA_PREVIEW=1')
            sources.append(SOURCE/'camera_preview_native.c')
        if plan.get('diagnostic_thumbnail'):
            flags.append('-DAHV_CAMERA_THUMBNAIL=1')
            sources.append(SOURCE/'camera_thumbnail.c')
    for source in sources:
        obj=out/(source.name+'.o');subprocess.run(['clang',*flags,'-c',str(source),'-o',str(obj)],check=True);objects.append(obj)
    script=out/'camera.ld';script.write_text(f'SECTIONS {{ . = 0x{base:x}; .text : {{ *(.text*) *(.rodata*) *(.data*) *(.bss*) }} . = ALIGN(4); camera_end = .; /DISCARD/ : {{ *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }} }}\nASSERT(camera_end <= 0x{limit:x}, "camera module overflow")\n')
    entry_name='ahv_camera_backend_configure' if app_backend else 'ahv_camera_native_probe'
    elf=out/'camera.elf';subprocess.run(['ld.lld','-T',str(script),'--entry='+entry_name,*map(str,objects),'-o',str(elf)],check=True)
    if subprocess.check_output(['llvm-nm','-u',str(elf)]).strip(): raise RuntimeError('unresolved camera symbols')
    symbols={line.split()[2]:int(line.split()[0],16) for line in subprocess.check_output(['llvm-nm','-an',str(elf)],text=True).splitlines() if len(line.split())==3}
    binary=out/'camera.bin';subprocess.run(['llvm-objcopy','-O','binary',str(elf),str(binary)],check=True)
    entry=symbols[entry_name]
    if not base <= entry < limit or entry & 3: raise RuntimeError('invalid camera entry')
    assert hashes=={n:hashlib.sha256((SOURCE/n).read_bytes()).hexdigest() for n in names}
    report={'entry':hex(entry),'base':hex(base),'limit':hex(limit),'bytes':binary.stat().st_size,'sha256':hashlib.sha256(binary.read_bytes()).hexdigest(),'source_sha256':hashes,'unresolved':[],'hardware_executed':False,'inherited_analog_adoption':bool(adopt_analog)}
    if app_backend:
        report.update(entry_action='configure only; no hardware access',
                      backend_api={n:hex(a) for n,a in symbols.items() if n.startswith('ahv_camera_backend_')},
                      caller_must_serialize_and_stop_before_shutdown=True)
    if plan:
        report['capture']={n:plan[n] for n in ('width','height','format','mclk_hz','provenance')}
        report['capture'].update(setting_count=len(settings),sensor_orientation=plan.get('sensor_orientation'),plan_sha256=hashlib.sha256(Path(plan_path).read_bytes()).hexdigest(),scratch_first='0x59000000',scratch_end='0x59100000',dma_physical='0x59001000',dma_bus='0x19001000',dma_fifo_word='0x06400400')
        if app_backend:
            report['capture'].update(scratch_end='0x59300000',ring_buffers=4,
                                      ring_allocation_stride=0xa0000,warmup_ms=700)
        if plan.get('stream'):
            report['capture']['stream']=plan['stream']
            report['capture']['diagnostics_period']=16 if plan.get('diagnostic_preview') else 1
        report['capture']['diagnostic_preview']=plan.get('diagnostic_preview',False)
        report['capture']['diagnostic_thumbnail']=plan.get('diagnostic_thumbnail',False)
        if plan.get('diagnostic_preview'):
            report['capture']['preview_scratch']={'first':'0x59100000','end':'0x59300000',
                'bgra_physical':'0x59101000','backup_physical':'0x59240000',
                'scanout_physical':'0x47c00000','rectangle':[270,1200,180,240],
                'rotation_degrees':plan.get('preview_rotation_degrees',90),
                'guest_framebuffer_written':False,'matrix':'BT.601 full-range'}
    (out/'report.json').write_text(json.dumps(report,indent=2)+'\n');return report
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True);p.add_argument('--base',type=lambda v:int(v,0),required=True);p.add_argument('--limit',type=lambda v:int(v,0),required=True);p.add_argument('--plan',type=Path);p.add_argument('--app-backend',action='store_true');a=p.parse_args();print(json.dumps(build(a.out,a.base,a.limit,a.plan,a.app_backend),indent=2))
