import copy
import hashlib
import json
import unittest

from applehv.camera_bindings import (
    emit_camera_header, validate_camera_bindings, verify_camera_prefixes)
from applehv.native_bindings import TABLE, select_bindings


class CameraBindingTests(unittest.TestCase):
    def profiles(self):
        return json.loads(TABLE.read_text())['profiles']

    def fixture(self, source):
        profile = copy.deepcopy(source)
        binding = profile['camera']
        data = {}
        records = list(binding['symbols'].values()) + [
            h['original'] for h in binding['hooks'].values()]
        for record in records:
            address = int(record['address'], 16) & ~1
            prefix = b'camera-' + address.to_bytes(4, 'little') + b'-safe'
            data[address, 16] = prefix
            record['prefix_sha256'] = hashlib.sha256(prefix).hexdigest()
        for hook in binding['hooks'].values():
            data[int(hook['address'], 16), 4] = int(
                hook['original']['address'], 16).to_bytes(4, 'little')
        return profile, data

    def test_build_selection_preserves_distinct_surface_and_gate_contracts(self):
        for name, source in self.profiles().items():
            profile = select_bindings(source['kernel_sha256'], name)
            binding = validate_camera_bindings(profile)
            header = emit_camera_header(profile)
            self.assertIn('#define AHV_CAMERA_CAPTURE_HOOK ', header)
            self.assertIn('#define AHV_CAMERA_ASYNC_RESULT ', header)
            self.assertEqual(binding['layout']['run_action_slot'],
                             0x8c if name == '4A102' else 0x84)
            self.assertEqual(binding['layout']['width_offset'],
                             0x38 if name == '4A102' else 0x58)
            self.assertEqual(binding['layout']['lock_flags'],
                             1 if name == '4A102' else 0)
            self.assertEqual(binding['layout']['init_slot'],
                             0x6c if name == '4A102' else 0x64)
            self.assertEqual(binding['layout']['stream_profile'],
                             0 if name == '4A102' else 1)
            self.assertEqual(binding['layout']['frame_quarter_turns'],
                             3 if name == '4A102' else 2)
            changed = copy.deepcopy(profile)
            changed['camera']['layout']['frame_quarter_turns'] = 0
            with self.assertRaisesRegex(ValueError, 'surface access contract'):
                emit_camera_header(changed)
            changed = copy.deepcopy(profile)
            changed['camera']['layout']['stream_profile'] ^= 1
            with self.assertRaisesRegex(ValueError, 'surface access contract'):
                emit_camera_header(changed)
            changed = copy.deepcopy(profile)
            changed['kernel_sha256'] = '0' * 64
            with self.assertRaisesRegex(ValueError, 'exact reviewed kernel'):
                emit_camera_header(changed)

    def test_all_prefixes_and_method_words_must_match_before_build(self):
        for source in self.profiles().values():
            profile, data = self.fixture(source)
            verify_camera_prefixes(profile, lambda a, n: data.get((a, n), b''))
            binding = profile['camera']
            for name, record in binding['symbols'].items():
                address = int(record['address'], 16) & ~1
                with self.subTest(symbol=name), self.assertRaisesRegex(ValueError, name):
                    verify_camera_prefixes(profile, lambda a, n:
                        b'\0' * n if a == address else data.get((a, n), b''))
            for name, hook in binding['hooks'].items():
                address = int(hook['address'], 16)
                with self.subTest(hook=name), self.assertRaisesRegex(ValueError, name):
                    verify_camera_prefixes(profile, lambda a, n:
                        b'\0' * n if a == address else data.get((a, n), b''))

    def test_incomplete_and_unsafe_layouts_reject(self):
        for source in self.profiles().values():
            for key, value in (('lock_slot', 3), ('width_offset', 0x100),
                               ('direction', True), ('iosurface', 2), ('stream_profile', 2)):
                changed = copy.deepcopy(source)
                changed['camera']['layout'][key] = value
                with self.subTest(field=key), self.assertRaises(ValueError):
                    validate_camera_bindings(changed)
            changed = copy.deepcopy(source)
            changed['camera']['hooks']['capture']['address'] = changed[
                'camera']['hooks']['close']['address']
            with self.assertRaisesRegex(ValueError, 'overlap'):
                validate_camera_bindings(changed)
            changed = copy.deepcopy(source)
            changed['camera']['symbols'].pop('create_gate')
            with self.assertRaisesRegex(ValueError, 'Incomplete'):
                validate_camera_bindings(changed)


if __name__ == '__main__':
    unittest.main()
