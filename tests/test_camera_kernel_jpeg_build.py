"""Synthetic ABI fixtures cross-link clean JPEG without Apple firmware bytes."""
import copy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from applehv.native_bindings import TABLE
from scripts import build_pinephone_camera_kernel_jpeg as builder
from scripts import build_pinephone_camera_service as service

ROOT = Path(__file__).resolve().parents[1]
def sha(data):return hashlib.sha256(data).hexdigest()

class KernelJpegBuildTests(unittest.TestCase):
    def fixture(self,directory):
        root=Path(directory); (root/'work').mkdir(); (root/'specs/guest').mkdir(parents=True)
        (root/'platform').symlink_to(ROOT/'platform',target_is_directory=True)
        profile=copy.deepcopy(json.loads(TABLE.read_text())['profiles']['7E18'])
        profile['build']='7E18'
        contract=json.loads((ROOT/'specs/guest/7e18-camera-kernel-jpeg.json').read_text())
        flat=bytearray(0x800000)
        camera=profile['camera']
        records=list(camera['symbols'].values())+[h['original'] for h in camera['hooks'].values()]
        records+=list(contract['symbols'].values())+[h['original'] for h in contract['hooks'].values()]
        for record in records:
            address=int(record['address'],16)&~1
            raw=bytes((address+i)%251 for i in range(16))
            record['prefix_sha256']=sha(raw)
            flat[address-0xc0000000:address-0xc0000000+16]=raw
        for h in camera['hooks'].values():
            struct.pack_into('<I',flat,int(h['address'],16)-0xc0000000,int(h['original']['address'],16))
        table=int(contract['method_table']['address'],16)-0xc0000000
        for i,name in enumerate(('decode_init','decode','encode_init','encode')):
            fields=(3,40,40) if i%2 else (0,0,0)
            struct.pack_into('<6I',flat,table+i*24,0,int(contract['hooks'][name]['original']['address'],16),0,*fields)
        contract['method_table']['sha256']=sha(flat[table:table+96])
        (root/'specs/guest/7e18-camera-kernel-jpeg.json').write_text(json.dumps(contract))
        kernel=root/'kernel'; kernel.write_bytes(b'original synthetic kernel JPEG fixture')
        f=root/'flat'; f.write_bytes(flat)
        return root,kernel,f,profile,contract

    def test_crosslink_clean_endpoint_and_reject_method_drift(self):
        with tempfile.TemporaryDirectory() as d:
            root,kernel,flat,profile,contract=self.fixture(d)
            with patch.object(builder,'ROOT',root),patch.object(builder,'select_bindings',return_value=profile):
                out=root/'work/jpeg'
                result=builder.build(out,kernel,flat)
                self.assertLess(result['bytes'],32768)
                self.assertEqual(result['apple_userland_words_modified'],0)
                self.assertFalse(result['signature_checks_modified'])
                self.assertFalse(result['hardware_executed'])
                self.assertFalse(result['decoder_supported'])
                self.assertNotEqual(result['entry'],result['shutdown_entry'])
                with self.assertRaises(ValueError):builder.build(out,kernel,flat)
                changed=bytearray(flat.read_bytes())
                changed[int(contract['hooks']['encode']['address'],16)-0xc0000000]^=1
                flat.write_bytes(changed)
                rejected=root/'work/rejected'
                with self.assertRaisesRegex(ValueError,'method table differs'):
                    builder.build(rejected,kernel,flat)
                self.assertFalse(rejected.exists())

    def test_service_rejects_text_patch_payload_before_sensor_read(self):
        with tempfile.TemporaryDirectory() as d:
            root,kernel,flat,profile,_=self.fixture(d)
            p=root/'work/fake';p.mkdir();(p/'jpeg.bin').write_bytes(b'fake')
            (p/'report.json').write_text(json.dumps(dict(passed=True,build='7E18',
                kernel_sha256=profile['kernel_sha256'],apple_userland_words_modified=14,
                signature_checks_modified=False,bytes=4,sha256=sha(b'fake'))))
            with patch.object(service,'ROOT',root),patch.object(service,'select_bindings',return_value=profile):
                out=root/'work/rejected'
                with self.assertRaisesRegex(ValueError,'clean kernel JPEG'):
                    service.build(out,0xc0828000,0xc0830000,'missing',kernel,flat,kernel_jpeg=p)
                self.assertFalse(out.exists())

    def test_output_validation_precedes_input_reads(self):
        with tempfile.TemporaryDirectory() as d:
            with patch.object(builder,'ROOT',Path(d)):
                with self.assertRaises(ValueError):builder.build(Path(d)/'outside','missing','missing')

if __name__=='__main__':unittest.main()
