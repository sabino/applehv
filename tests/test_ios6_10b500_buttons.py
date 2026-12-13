"""Original virtual TWO-input policy and exact footprint guards; no firmware."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from applehv import ios6_10b500_buttons as b
from applehv import ios6_10b500_pmgr as pmgr
from applehv import ios6_10b500_qemu as base
ROOT=Path(__file__).resolve().parents[1]
class Ios6VirtualButtonsTests(unittest.TestCase):
    def test_real_modeled_state_debounce_disable_and_unknown_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            target=Path(tmp)/'fixture';src=ROOT/'platform/native/ios6-10b500-buttons'
            subprocess.run([shutil.which('cc'),'-std=c17','-Wall','-Wextra','-Werror',
              '-fsanitize=address,undefined','-fno-sanitize-recover=all','-I',str(src),
              str(ROOT/'tests/ios6_buttons_frontend_test.c'),str(src/'frontend.c'),'-o',str(target)],
              check=True,capture_output=True,text=True)
            run=subprocess.run([str(target)],check=True,capture_output=True,text=True,
              env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'},timeout=10)
            self.assertEqual(run.stdout.strip(),'SYNTHETIC_IOS6_TWO_VIRTUAL_BUTTONS_PASS')
    def test_thumb_branch_geometry(self):
        self.assertEqual(b.thumb_branch(0x1000,0x1005),bytes.fromhex('00f000b8'))
        with self.assertRaises(ValueError):b.thumb_branch(1,5)
        with self.assertRaises(ValueError):b.thumb_branch(0,0x2000004)
    def test_stage_keeps_every_other_byte_and_rejects_live_tail_and_data_escape(self):
        # Independent synthetic guard values; no Apple input/code in this test.
        image=bytearray(0x9a0000)
        image[b.CODE_VIRTUAL-base.VIRTUAL_BASE:b.CODE_VIRTUAL-base.VIRTUAL_BASE+b.CODE_BYTES]=bytes.fromhex('00de')*(b.CODE_BYTES//2)
        names={'ENTRY_SHA256':base.sha256(bytes(4)),
          'VTABLE_SHA256':base.sha256(bytes(b.VTABLE_BYTES)),
          'HID_SHA256':base.sha256(bytes(b.HID_BYTES)),
          'PMGR_CODE_SHA256':base.sha256(bytes(b.PMGR_CODE_BYTES))}
        symbols={n:b.CODE_VIRTUAL+1 for n in b.NATIVE_FUNCTIONS}
        symbols.update(ctx=b.DATA_VIRTUAL,buttons_data_end=b.DATA_VIRTUAL+1024)
        with patch.multiple(b,**names):
            out,changes=b.stage_adapter(bytes(image),symbols,bytes.fromhex('704700bf'))
            allowed=set(range(b.CODE_VIRTUAL-base.VIRTUAL_BASE,b.CODE_VIRTUAL-base.VIRTUAL_BASE+4))|set(range(b.ENTRY_VIRTUAL-base.VIRTUAL_BASE,b.ENTRY_VIRTUAL-base.VIRTUAL_BASE+4))
            self.assertTrue(all(a==z or i in allowed for i,(a,z) in enumerate(zip(image,out))))
            self.assertEqual(changes[0]['inputs'],['P','H']);self.assertFalse(changes[0]['physical_irq'])
            bad=bytearray(image);bad[b.CODE_VIRTUAL-base.VIRTUAL_BASE]^=1
            with self.assertRaises(ValueError):b.stage_adapter(bytes(bad),symbols,bytes(4))
            with self.assertRaises(ValueError):b.stage_adapter(bytes(image),{**symbols,'buttons_data_end':b.DATA_LIMIT+4},bytes(4))
            with self.assertRaises(ValueError):b.stage_adapter(bytes(image),{**symbols,'polling':b.CODE_VIRTUAL+b.CODE_BYTES+1},bytes(4))
            protected=bytearray(bytes.fromhex('00de')*((b.PMGR_DORMANT_ENTRIES[0]-b.CODE_VIRTUAL+2)//2))
            protected[-2:]=bytes(2)
            with self.assertRaises(ValueError):b.stage_adapter(bytes(image),symbols,bytes(protected))
            bad=bytearray(image);bad[b.HID_VIRTUAL-base.VIRTUAL_BASE]^=1
            with self.assertRaises(ValueError):b.stage_adapter(bytes(bad),symbols,bytes(4))

    def test_actual_native_partial_rollback_owner_disable_and_teardown(self):
        with tempfile.TemporaryDirectory() as tmp:
            target=Path(tmp)/'native';src=ROOT/'platform/native/ios6-10b500-buttons'
            subprocess.run([shutil.which('cc'),'-std=c17','-Wall','-Wextra','-Werror',
              '-fsanitize=address,undefined','-fno-sanitize-recover=all',
              '-DAHV_IOS6_BUTTONS_HOST_TEST=1','-I',str(src),
              str(ROOT/'tests/ios6_buttons_native_test.c'),str(src/'frontend.c'),str(src/'native.c'),'-o',str(target)],
              check=True,capture_output=True,text=True)
            run=subprocess.run([str(target)],check=True,capture_output=True,text=True,
              env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'},timeout=10)
            self.assertEqual(run.stdout.strip(),'SYNTHETIC_IOS6_BUTTONS_NATIVE_LIFECYCLE_PASS')

    def test_actual_arm_build_fits_original_padding_and_preserves_dormant_entries(self):
        import importlib.util
        spec=importlib.util.spec_from_file_location('_buttons_runner_test',ROOT/'scripts/run_ios6_10b500_buttons_qemu.py')
        runner=importlib.util.module_from_spec(spec);spec.loader.exec_module(runner)
        with self.assertRaises(ValueError):runner.run(None,None,None,None,ROOT/'work/unused',0)
        with tempfile.TemporaryDirectory(dir=ROOT/'work',prefix='test-ios6-buttons-') as tmp:
            out=Path(tmp)/'build';code,symbols,receipt=runner.build(out)
            self.assertLessEqual(len(code),b.CODE_BYTES)
            self.assertLessEqual(symbols['buttons_data_end'],b.DATA_LIMIT)
            self.assertTrue(receipt['no_relocations'] and receipt['no_undefined_symbols'])
            for e in b.PMGR_DORMANT_ENTRIES:
                off=e-b.CODE_VIRTUAL
                if off<len(code):self.assertEqual(code[off:off+2],bytes.fromhex('00de'))
            with self.assertRaises(FileExistsError):runner.build(out)
        with self.assertRaises(ValueError):runner.build(Path('/tmp/ios6-buttons-forbidden'))
