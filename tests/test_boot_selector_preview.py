import importlib.util
from pathlib import Path
import shutil
import tempfile
import unittest

spec=importlib.util.spec_from_file_location('selector_preview',Path(__file__).resolve().parents[1]/'scripts/build_boot_selector_preview.py')
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)

class PreviewBuilderTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which('clang'),'clang required for WASM adapter')
    def test_original_c_build_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            out=Path(tmp)/'preview';report=module.build(out)
            self.assertEqual((out/'menu.wasm').read_bytes()[:4],b'\0asm')
            html=(out/'index.html').read_text();self.assertNotIn('__WASM_BASE64__',html)
            self.assertIn('WebAssembly.instantiate',html);self.assertFalse(report['physical_executed'])
            before=(out/'index.html').read_bytes()
            with self.assertRaises(FileExistsError):module.build(out)
            self.assertEqual((out/'index.html').read_bytes(),before)

if __name__=='__main__':unittest.main()
