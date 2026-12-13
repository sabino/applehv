"""Original synthetic inputs exercise every final-halt image guard."""
import copy
import hashlib
import unittest
from applehv.halt_bindings import select_halt_bindings,verify_halt_images,emit_halt_header,validate_halt_bindings

SHA='f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9'
class HaltBindingsTests(unittest.TestCase):
    def fixture(self):
        p=copy.deepcopy(select_halt_bindings(SHA,'7E18'))
        blobs={n:bytearray(s['bytes']) for n,s in p['images'].items()}
        for n,s in p['symbols'].items():
            raw=bytes(range(16));o=(s['address']&~1)-p['images'][s['image']]['base']
            blobs[s['image']][o:o+16]=raw
            s['prefix_sha256']=hashlib.sha256(raw).hexdigest()
        for n,b in blobs.items():p['images'][n]['sha256']=hashlib.sha256(b).hexdigest()
        return p,blobs
    def test_all_images_and_prefixes_required(self):
        p,b=self.fixture();verify_halt_images(p,b['kernel'],b['storage'],b['policy'])
        self.assertIn('0xc08345ed',emit_halt_header(p))
        for name in b:
            with self.subTest(name=name):
                bad=dict(b);bad[name]=bad[name][:-1]
                with self.assertRaisesRegex(ValueError,'image differs'):verify_halt_images(p,bad['kernel'],bad['storage'],bad['policy'])
                bad=dict(b);bad[name]=bytearray(bad[name]);bad[name][0]^=1
                with self.assertRaisesRegex(ValueError,'image differs'):verify_halt_images(p,bad['kernel'],bad['storage'],bad['policy'])
        for name in p['symbols']:
            bad=copy.deepcopy(p);bad['symbols'][name]['prefix_sha256']='0'*64
            with self.assertRaisesRegex(ValueError,'prefix differs'):verify_halt_images(bad,b['kernel'],b['storage'],b['policy'])
    def test_unknown_build_layout_or_policy_rejects(self):
        with self.assertRaises(ValueError):select_halt_bindings('0'*64,'7E18')
        with self.assertRaises(ValueError):select_halt_bindings('82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f','4A102')
        p,_=self.fixture()
        for key,value in [('native_watchdog_enabled',True),('policy','guess')]:
            bad=copy.deepcopy(p);bad[key]=value
            with self.assertRaises(ValueError):validate_halt_bindings(bad)
        bad=copy.deepcopy(p);bad['symbols']['drain']['address']+=2
        with self.assertRaises(ValueError):validate_halt_bindings(bad)
        bad=copy.deepcopy(p);bad['images']['policy']['base']+=65536
        with self.assertRaises(ValueError):validate_halt_bindings(bad)
if __name__=='__main__':unittest.main()
