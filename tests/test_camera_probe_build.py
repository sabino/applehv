"""Cross-build original camera code with no firmware inputs."""
import tempfile, unittest, json, subprocess
from pathlib import Path
from scripts.build_pinephone_camera_probe import build, read_plan
class CameraProbeBuildTests(unittest.TestCase):
    def test_bounded_arm_module_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as d:
            out=Path(d)/'camera';r=build(out,0x10000,0x18000)
            self.assertLess(r['bytes'],32768)
            self.assertEqual(r['unresolved'],[])
            self.assertFalse(r['hardware_executed'])
            self.assertEqual((out/'camera.elf').read_bytes()[4],1)
            with self.assertRaises(FileExistsError):build(out,0x10000,0x18000)
    def test_bad_slot(self):
        with self.assertRaises(ValueError):build(Path('/unused'),1,0x1000)
    def test_app_backend_crossbuild_and_exclusive_reservation(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'synthetic.json'
            plan={'width':640,'height':480,'format':'UYVY','mclk_hz':24000000,
                  'provenance':'synthetic link fixture; never a sensor mode',
                  'settings':[{'register':0x3008,'value':0x42,'mask':0,'delay_ms':0}]}
            p.write_text(json.dumps(plan))
            r=build(Path(d)/'backend',0x10000,0x18000,p,app_backend=True)
            self.assertEqual(r['unresolved'],[])
            self.assertEqual(r['capture']['scratch_end'],'0x59300000')
            self.assertEqual(r['capture']['ring_buffers'],4)
            self.assertFalse(r['hardware_executed'])
            self.assertEqual(len(r['backend_api']),10)
            for name in ('begin','poll','release','sample','end','ticks','state','configure',
                         'sensor_read','sensor_write'):
                self.assertIn('ahv_camera_backend_'+name,r['backend_api'])
            with self.assertRaises(ValueError):
                build(Path(d)/'missing',0x10000,0x18000,app_backend=True)
            plan.update(width=320,height=240);p.write_text(json.dumps(plan))
            with self.assertRaises(ValueError):
                build(Path(d)/'qvga',0x10000,0x18000,p,app_backend=True)
            plan.update(width=640,height=480,diagnostic_preview=True,
                        stream={'warmup_ms':500,'samples':1,'period_ms':500})
            p.write_text(json.dumps(plan))
            with self.assertRaises(ValueError):
                build(Path(d)/'alias',0x10000,0x18000,p,app_backend=True)
    def test_capture_crossbuild_with_attributed_synthetic_plan(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'synthetic.json'
            plan={'width':640,'height':480,'format':'UYVY','mclk_hz':24000000,
                  'provenance':'synthetic host fixture; never a sensor mode',
                  'settings':[{'register':0x3008,'value':0x42,'mask':0,'delay_ms':0}]}
            p.write_text(json.dumps(plan));r=build(Path(d)/'capture',0x10000,0x1a000,p)
            self.assertEqual(r['capture']['dma_physical'],'0x59001000')
            self.assertEqual(r['capture']['dma_bus'],'0x19001000')
            self.assertEqual(r['capture']['dma_fifo_word'],'0x06400400')
            self.assertEqual(r['unresolved'],[]);self.assertFalse(r['hardware_executed'])
            disassembly=subprocess.check_output(['llvm-objdump','-d',str(Path(d)/'capture/camera_native.c.o')],text=True)
            self.assertRegex(disassembly,r'mcr\s+p15.*c7,\s*c14,\s*#0x1')
            self.assertRegex(disassembly,r'mcr\s+p15.*c7,\s*c6,\s*#0x1')
            self.assertIn('dsb\tsy',disassembly)
            plan['stream']={'warmup_ms':500,'samples':64,'period_ms':500}
            p.write_text(json.dumps(plan));r=build(Path(d)/'stream',0x10000,0x1a000,p)
            self.assertEqual(r['capture']['stream'],plan['stream'])
            plan['diagnostic_preview']=True;p.write_text(json.dumps(plan))
            r=build(Path(d)/'preview',0x10000,0x1c000,p)
            self.assertEqual(r['unresolved'],[])
            self.assertEqual(r['capture']['preview_scratch']['rectangle'],[270,1200,180,240])
            self.assertFalse(r['capture']['preview_scratch']['guest_framebuffer_written'])
            plan['sensor_orientation']={'flip':True,'mirror':False}
            plan['preview_rotation_degrees']=270;p.write_text(json.dumps(plan))
            r=build(Path(d)/'oriented',0x10000,0x1c000,p)
            self.assertEqual(r['capture']['setting_count'],3)
            self.assertEqual(r['capture']['sensor_orientation'],plan['sensor_orientation'])
            generated=(Path(d)/'oriented/settings.generated.c').read_text()
            self.assertIn('{0x3820,0x06,0x06,0}',generated)
            self.assertIn('{0x3821,0x00,0x06,0}',generated)
            self.assertEqual(r['capture']['preview_scratch']['rotation_degrees'],270)
            for orientation in ({'flip':1,'mirror':False},{'flip':True},[],None):
                if orientation is None:continue
                plan['sensor_orientation']=orientation;p.write_text(json.dumps(plan))
                with self.assertRaises(ValueError):read_plan(p)
            del plan['sensor_orientation']
            plan['diagnostic_preview']='yes';p.write_text(json.dumps(plan))
            with self.assertRaises(ValueError):read_plan(p)
            del plan['diagnostic_preview']
            plan['diagnostic_thumbnail']=True;p.write_text(json.dumps(plan))
            r=build(Path(d)/'thumbnail',0x10000,0x1c000,p)
            self.assertTrue(r['capture']['diagnostic_thumbnail'])
            self.assertFalse(r['capture']['diagnostic_preview'])
            del plan['diagnostic_thumbnail']
            plan['stream']['samples']=513;p.write_text(json.dumps(plan))
            with self.assertRaises(ValueError):read_plan(p)
            del plan['stream']
            for reg,value,mask in ((0x3100,0,0),(0x3008,2,0),(0x3008,0x42,0x40)):
                plan['settings'][0].update(register=reg,value=value,mask=mask)
                p.write_text(json.dumps(plan))
                with self.assertRaises(ValueError):read_plan(p)
