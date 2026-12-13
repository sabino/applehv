"""Decode original kernel JPEG output with an independent JPEG decoder."""
import ctypes
import io
from pathlib import Path
import subprocess
import tempfile
import unittest

try:
    from PIL import Image
except ImportError:
    Image = None

ROOT = Path(__file__).resolve().parents[1]

class Surface(ctypes.Structure):
    _fields_ = [('pixels',ctypes.c_void_p),('bytes',ctypes.c_size_t),
                ('width',ctypes.c_uint32),('height',ctypes.c_uint32),
                ('stride',ctypes.c_uint32)]

@unittest.skipUnless(Image is not None, 'optional independent Pillow decoder unavailable')
class KernelJpegTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        library = Path(cls.directory.name)/'jpeg.so'
        subprocess.run(['cc','-shared','-fPIC','-O2','-Wall','-Wextra','-Werror',
            str(ROOT/'platform/native/pinephone-xnu-input/camera_kernel_jpeg.c'),
            '-o',str(library)],check=True,capture_output=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.encode = cls.lib.ahv_camera_kernel_jpeg_encode
        cls.encode.argtypes = [ctypes.POINTER(Surface),ctypes.c_uint32,
            ctypes.c_void_p,ctypes.c_size_t,ctypes.POINTER(ctypes.c_size_t)]
        cls.encode.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def image(self,width,height,full=False,color=(128,128),capacity=0x12c000):
        stride = width*2+16
        data = bytearray([0xa5])*(stride*height)
        for y in range(height):
            for x in range(0,width,2):
                a = (x*255//max(width-1,1)) if full else 16+x*219//max(width-1,1)
                b = ((x+1)*255//max(width-1,1)) if full else 16+(x+1)*219//max(width-1,1)
                at = y*stride+x*2
                data[at:at+4] = bytes((a,color[0],b,color[1]))
        before = bytes(data)
        source = (ctypes.c_uint8*len(data)).from_buffer(data)
        out = (ctypes.c_uint8*(capacity+32))(*([0xa5]*(capacity+32)))
        s = Surface(ctypes.addressof(source),len(data),width,height,stride)
        used = ctypes.c_size_t(999)
        rc = self.encode(ctypes.byref(s),0x79757666 if full else 0x79757673,
            ctypes.addressof(out)+16,capacity,ctypes.byref(used))
        self.assertEqual(bytes(out[:16]),bytes([0xa5])*16)
        self.assertEqual(bytes(out[16+capacity:]),bytes([0xa5])*16)
        self.assertEqual(bytes(source),before)
        if rc: return rc,used.value,None
        with Image.open(io.BytesIO(bytes(out[16:16+used.value]))) as decoded:
            decoded.load()
            return rc,used.value,decoded.convert('RGB').copy()

    def test_video_and_full_range_gradient(self):
        for full in (False,True):
            with self.subTest(full_range=full):
                rc,used,image = self.image(160,96,full)
                self.assertEqual(rc,0); self.assertGreater(used,400)
                self.assertEqual(image.size,(160,96))
                for x in (0,40,80,120,159):
                    expected = x*255/159
                    self.assertTrue(all(abs(v-expected)<7 for v in image.getpixel((x,48))))

    def test_chroma_and_partial_mcu_edges(self):
        rc,_,image = self.image(18,9,True,(90,180))
        self.assertEqual(rc,0); self.assertEqual(image.size,(18,9))
        r,g,b = image.getpixel((8,4))
        self.assertGreater(r,g+40); self.assertGreater(g,b+30)
        self.assertTrue(all(v>=235 for v in image.getpixel((17,8))[:1]))

    def test_stock_still_geometry_decodes(self):
        rc,used,image = self.image(1600,1200)
        self.assertEqual(rc,0); self.assertEqual(image.size,(1600,1200))
        self.assertLess(used,0x12c000)
        self.assertTrue(all(abs(v-128)<5 for v in image.getpixel((800,600))))

    def test_insufficient_output_has_zero_length(self):
        rc,used,image = self.image(160,96,capacity=500)
        self.assertEqual((rc,used,image),(-2,0,None))

if __name__=='__main__':unittest.main()
