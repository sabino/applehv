"""Synthetic guard coverage for the accepted camera module replacement."""
import copy
import hashlib
import struct
import unittest
from applehv.camera_manual_profile import arm_branch, replace_camera_payload


def fixture():
    old_code, code = b'\x42' * 4096, b'\x73' * 4096
    old = dict(module_entry='0xc06b4100',
               module_sha256=hashlib.sha256(old_code).hexdigest(),
               symbols={'ahv_camera_app_bsd_boot': '0xc06b4200'})
    new = dict(module_entry='0xc06b4300',
               module_sha256=hashlib.sha256(code).hexdigest(),
               symbols={'ahv_camera_app_bsd_boot': '0xc06b4400'})
    audio, timer = bytearray(0x4000), bytearray(65536)
    audio[0x2ee8:0x2eec] = arm_branch(0xc06b2ee8, 0xc06b4100)
    audio.extend(old_code); struct.pack_into('<I', timer, 0x8d68, 0xc06b4200)
    return audio, timer, code, old, new


class ManualCameraProfileTests(unittest.TestCase):
    def test_replacement_retains_audio_and_bsd_cleanup_outside_owned_hooks(self):
        audio, timer, code, old, new = fixture()
        a, t = replace_camera_payload(audio, timer, code, old, new)
        self.assertEqual(a[:0x2ee8], audio[:0x2ee8])
        self.assertEqual(a[0x2eec:0x4000], audio[0x2eec:0x4000])
        self.assertEqual(a[0x4000:], code)
        self.assertEqual(t[:0x8d68], timer[:0x8d68])
        self.assertEqual(t[0x8d6c:], timer[0x8d6c:])
        self.assertEqual(struct.unpack_from('<I', t, 0x8d68)[0], 0xc06b4400)

    def test_rejects_stale_payload_probe_or_cleanup_pointer(self):
        for offset in (0x2ee8, 0x4000):
            audio, timer, code, old, new = fixture(); audio[offset] ^= 1
            with self.assertRaises(ValueError):
                replace_camera_payload(audio, timer, code, old, new)
        audio, timer, code, old, new = fixture(); timer[0x8d68] ^= 1
        with self.assertRaisesRegex(ValueError, 'binding differs'):
            replace_camera_payload(audio, timer, code, old, new)

    def test_rejects_oversize_wrong_hash_and_entry_outside_slot(self):
        audio, timer, code, old, new = fixture()
        for candidate in (b'', code[:-1], code + bytes(32768)):
            with self.assertRaises(ValueError):
                replace_camera_payload(audio, timer, candidate, old, new)
        with self.assertRaisesRegex(ValueError, 'hash differs'):
            replace_camera_payload(audio, timer, b'\x74' * len(code), old, new)
        for address in ('0xc06b3000', '0xc06bc000', '0xc06b4301'):
            bad = copy.deepcopy(new); bad['module_entry'] = address
            with self.assertRaisesRegex(ValueError, 'ARM slot'):
                replace_camera_payload(audio, timer, code, old, bad)
