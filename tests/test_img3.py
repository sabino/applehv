"""Original fixtures cover IMG3 bounds without Apple bytes or keys."""
import json
from pathlib import Path
import struct
import tempfile
import unittest

from applehv.cli import main
from applehv.firmware import InputError, inspect_img3


def tag(name, data):
    padded=(len(data)+3)&~3
    return struct.pack('<4sII',name[::-1],12+padded,len(data))+data+b'\0'*(padded-len(data))


def image(tags, signature=0):
    body=b''.join(tags)
    return struct.pack('<4sIII4s',b'3gmI',20+len(body),len(body),signature,b'tset')+body


class Img3Tests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.path=Path(self.tmp.name)/'input.img3'

    def tearDown(self):
        self.tmp.cleanup()

    def read(self, data):
        self.path.write_bytes(data)
        before=self.path.read_bytes()
        result=inspect_img3(self.path)
        self.assertEqual(self.path.read_bytes(),before)
        return result

    def test_plain_inventory_and_cli(self):
        result=self.read(image([tag(b'DATA',b'ORIGINAL-SYNTHETIC')]))
        self.assertFalse(result['keybag_present']);self.assertFalse(result['executed'])
        self.assertEqual(result['data']['payload_size_bytes'],18)
        output=self.path.with_suffix('.json')
        self.assertEqual(main(['inspect-img3',str(self.path),'--output',str(output)]),0)
        self.assertEqual(json.loads(output.read_text()),result)
        self.assertEqual(main(['inspect-img3',str(self.path),'--output',str(output)]),2)

    def test_key_material_is_never_emitted(self):
        data=b'PRIVATE-FIXTURE!'*4
        result=self.read(image([tag(b'DATA',b'ENC'),tag(b'KBAG',struct.pack('<II',1,128)+data)]))
        self.assertEqual(result['keybags'],[{'modifier':1,'key_bits':128}])
        self.assertNotIn('PRIVATE',json.dumps(result))

    def test_signature_offset_and_unknown_tag(self):
        data=tag(b'DATA',b'EXAMPLE');unknown=tag(b'NEW!',b'X')
        result=self.read(image([data,unknown,tag(b'SHSH',b'SYNTHETIC')],len(data)+len(unknown)))
        self.assertEqual(result['signature_offset'],20+len(data)+len(unknown))
        self.assertEqual(result['tags'][1]['tag'],'NEW!')

    def test_invalid_headers_and_tags(self):
        good=image([tag(b'DATA',b'OK')])
        bad_length=bytearray(good);struct.pack_into('<I',bad_length,24,0x10000)
        bad_payload=bytearray(good);struct.pack_into('<I',bad_payload,28,100)
        cases=[b'3gmI',b'NOPE'+good[4:],good[:-1],bad_length,bad_payload,
               image([tag(b'TYPE',b'test')]),image([tag(b'DATA',b'A'),tag(b'DATA',b'B')]),
               image([tag(b'DATA',b'A'),tag(b'KBAG',b'X')]),
               image([tag(b'DATA',b'A'),tag(b'KBAG',struct.pack('<II',1,512)+b'X'*80)]),
               image([tag(b'DATA',b'A'),tag(b'SHSH',b'S')],1)]
        for case in cases:
            with self.subTest(length=len(case)),self.assertRaises(InputError):self.read(case)

    def test_tag_limit_and_symlink(self):
        with self.assertRaises(InputError):self.read(image([tag(b'DATA',b'A')]+[tag(b'NEW!',b'')]*4096))
        self.path.write_bytes(image([tag(b'DATA',b'OK')]))
        link=self.path.with_suffix('.link');link.symlink_to(self.path)
        with self.assertRaises(InputError):inspect_img3(link)


if __name__=='__main__':unittest.main()
