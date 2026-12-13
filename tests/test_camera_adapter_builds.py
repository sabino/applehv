"""Original synthetic inputs exercise builders; no Apple files are read."""
import copy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from applehv.native_bindings import TABLE
from scripts import build_pinephone_camera_encode as encoder
from scripts import build_pinephone_camera_launch as launcher
from scripts import build_pinephone_camera_service as service

ROOT = Path(__file__).resolve().parents[1]


def digest(data):
    return hashlib.sha256(data).hexdigest()


class CameraAdapterBuildTests(unittest.TestCase):
    def root(self, directory):
        root = Path(directory)
        (root / 'work').mkdir()
        (root / 'specs/guest').mkdir(parents=True)
        (root / 'platform').symlink_to(ROOT / 'platform', target_is_directory=True)
        kernel = root / 'kernel'
        kernel.write_bytes(b'original synthetic camera builder fixture')
        return root, kernel

    def test_service_crosslinks_both_builds_with_shared_backend(self):
        for name, source in json.loads(TABLE.read_text())['profiles'].items():
            with self.subTest(build=name), tempfile.TemporaryDirectory() as directory:
                root, kernel = self.root(directory)
                profile = copy.deepcopy(source)
                profile['build'] = name
                flat = bytearray(0x800000)
                binding = profile['camera']
                records = list(binding['symbols'].values()) + [
                    h['original'] for h in binding['hooks'].values()]
                for record in records:
                    address = int(record['address'], 16) & ~1
                    # Address-based original bytes keep overlapping 16-byte
                    # function guards consistent in the same flat fixture.
                    data = bytes((address + i) % 251 for i in range(16))
                    record['prefix_sha256'] = digest(data)
                    offset = address - 0xc0000000
                    flat[offset:offset + 16] = data
                for h in binding['hooks'].values():
                    struct.pack_into('<I', flat, int(h['address'], 16) - 0xc0000000,
                                     int(h['original']['address'], 16))
                flat_path = root / 'flat'; flat_path.write_bytes(flat)
                plan = root / 'plan.json'
                plan.write_text(json.dumps(dict(width=640, height=480, format='UYVY',
                    mclk_hz=24000000, provenance='Original synthetic fixture, not a sensor mode',
                    settings=[dict(register=0x3008, value=0x42, mask=0, delay_ms=0)])))
                out = root / 'work/service'
                with patch.object(service, 'ROOT', root), patch.object(
                        service, 'select_bindings', return_value=profile):
                    report = service.build(out, 0xc0828000, 0xc0838000,
                                           plan, kernel, flat_path)
                    self.assertEqual(report['build'], name)
                    self.assertEqual(report['inherited_analog_adoption'], name == '7E18')
                    self.assertEqual(report['shared_backend']['inherited_analog_adoption'], name == '7E18')
                    self.assertFalse(report['hardware_executed'])
                    self.assertLess(report['bytes'], 65536)
                    self.assertEqual(report['shared_backend']['capture']['ring_buffers'], 4)
                    self.assertNotEqual(report['entry'], report['shutdown_entry'])
                    with self.assertRaises(ValueError):
                        service.build(out, 0xc0828000, 0xc0838000, plan, kernel, flat_path)
                    flat[int(binding['hooks']['capture']['address'], 16) - 0xc0000000] ^= 1
                    flat_path.write_bytes(flat)
                    rejected = root / 'work/rejected'
                    with self.assertRaisesRegex(ValueError, 'method table differs'):
                        service.build(rejected, 0xc0828000, 0xc0838000,
                                      plan, kernel, flat_path)
                    self.assertFalse(rejected.exists())

    def app_fixture(self, root, kernel, native=False):
        app_name = '7e18-camera-native-encoding.json' if native else '7e18-camera-encoding.json'
        contract = json.loads((ROOT / 'specs/guest' / app_name).read_text())
        launch = json.loads((ROOT / 'specs/guest/7e18-camera-launch.json').read_text())
        flat = bytearray(0x10000)
        cache = bytearray(0x11000)
        struct.pack_into('<II', cache, 16, 32, 1)
        struct.pack_into('<QQQII', cache, 32, 0x30000000, 0x10000, 0x1000, 5, 5)
        index = 0
        for image in contract['images'].values():
            for symbol, record in image['symbols'].items():
                address = 0x30001000 + index * 64
                raw = hashlib.sha256(('synthetic-' + symbol).encode()).digest()[:16]
                cache[0x1000 + address - 0x30000000:0x1010 + address - 0x30000000] = raw
                record.update(address=hex(address | (record['state'] == 'thumb')),
                              prefix_sha256=digest(raw))
                index += 1
        relocated_guards = []
        for i, guard in enumerate(contract['runtime_guards']):
            address = 0x30003000 + i * 256
            relocated_guards.append((int(guard['address'], 16), guard['bytes'], address))
            raw = bytes((i + 1,)) * guard['bytes']
            cache[address - 0x30000000 + 0x1000:address - 0x30000000 + 0x1000 + len(raw)] = raw
            guard.update(address=hex(address), sha256=digest(raw))
        for word in contract['runtime_words']:
            old_address = int(word['address'], 16)
            locations = [new + old_address - old for old, length, new in relocated_guards
                         if old <= old_address and old_address + 4 <= old + length]
            self.assertEqual(len(locations), 1)
            word['address'] = hex(locations[0])
        contract['runtime_words'].sort(key=lambda w: int(w['address'], 16))
        for i, record in enumerate(launch['symbols'].values()):
            address = 0xc0001000 + i * 64
            raw = bytes((0x80 + i,)) * 16
            flat[address - 0xc0000000:address - 0xc0000000 + 16] = raw
            record.update(address=hex(address | (record['state'] == 'thumb')), prefix_sha256=digest(raw))
        for i, hook in enumerate(launch['hooks'].values()):
            hook.update(address=hex(0xc0002000 + i * 4))
            struct.pack_into('<I', flat, 0x2000 + i * 4, int(hook['original'], 16))
        kernel_hash = digest(kernel.read_bytes())
        contract.update(kernel_sha256=kernel_hash, cache_sha256=digest(cache))
        launch['kernel_sha256'] = kernel_hash
        (root / 'specs/guest' / app_name).write_text(json.dumps(contract))
        (root / 'specs/guest/7e18-camera-launch.json').write_text(json.dumps(launch))
        (root / 'flat').write_bytes(flat); (root / 'cache').write_bytes(cache)
        return contract, launch, dict(build='7E18', kernel_sha256=kernel_hash)

    def test_encoder_and_launch_crosslink_then_reject_changed_inputs(self):
        with tempfile.TemporaryDirectory() as directory:
            root, kernel = self.root(directory)
            contract, launch, profile = self.app_fixture(root, kernel)
            encoded = root / 'work/encode'; cache = root / 'cache'; flat = root / 'flat'
            with patch.object(encoder, 'ROOT', root), patch.object(
                    encoder, 'select_bindings', return_value=profile), patch.object(
                    launcher, 'ROOT', root), patch.object(
                    launcher, 'select_bindings', return_value=profile):
                er = encoder.build(encoded, kernel, cache)
                self.assertLessEqual(er['bytes'], 4096)
                self.assertEqual(er['guarded_api_count'], 24)
                out = root / 'work/launch'
                lr = launcher.build(out, kernel, flat, cache, encoded, 0xc0818000, 0xc0820000,
                                    diagnostic_userland_text=True)
                self.assertEqual(lr['patch_word_count'], 11)
                self.assertEqual(lr['runtime_guard_count'], 30)
                self.assertFalse(lr['image_modified'])
                self.assertEqual({h['name'] for h in lr['hooks']}, {'shared_map', 'shared_check'})
                changed = bytearray((encoded / 'encode.bin').read_bytes()); changed[0] ^= 1
                (encoded / 'encode.bin').write_bytes(changed)
                rejected = root / 'work/changed'
                with self.assertRaisesRegex(ValueError, 'Encoding helper changed'):
                    launcher.build(rejected, kernel, flat, cache, encoded, 0xc0818000, 0xc0820000,
                                   diagnostic_userland_text=True)
                self.assertFalse(rejected.exists())
                record = next(iter(contract['images']['IOSurface']['symbols'].values()))
                record['prefix_sha256'] = '0' * 64
                (root / 'specs/guest/7e18-camera-encoding.json').write_text(json.dumps(contract))
                with self.assertRaisesRegex(ValueError, 'API guard changed'):
                    encoder.build(rejected, kernel, cache)
                self.assertFalse(rejected.exists())
                slot = int(next(iter(launch['hooks'].values()))['address'], 16) - 0xc0000000
                changed = bytearray(flat.read_bytes()); changed[slot] ^= 1; flat.write_bytes(changed)
                with self.assertRaisesRegex(ValueError, 'syscall hook changed'):
                    launcher.build(rejected, kernel, flat, cache, encoded, 0xc0818000, 0xc0820000,
                                   diagnostic_userland_text=True)
                self.assertFalse(rejected.exists())

    def test_output_and_slot_rejections_happen_before_reading_inputs(self):
        with tempfile.TemporaryDirectory() as directory:
            root, kernel = self.root(directory)
            with patch.object(encoder, 'ROOT', root), patch.object(service, 'ROOT', root):
                with self.assertRaises(ValueError): encoder.build(root / 'outside', kernel, 'missing')
                with self.assertRaises(ValueError): encoder.build(root / 'work/bad', kernel, 'missing', 3)
                with self.assertRaises(ValueError): service.build(root / 'work/bad', 1, 2, 'missing', kernel, 'missing')

    def test_native_compressed_surface_and_mediaserver_contract_crosslink(self):
        with tempfile.TemporaryDirectory() as directory:
            root, kernel = self.root(directory)
            contract, _, profile = self.app_fixture(root, kernel, native=True)
            encoded = root / 'work/native-encode'
            with patch.object(encoder, 'ROOT', root), patch.object(
                    encoder, 'select_bindings', return_value=profile), patch.object(
                    launcher, 'ROOT', root), patch.object(
                    launcher, 'select_bindings', return_value=profile):
                er = encoder.build(encoded, kernel, root / 'cache', native=True)
                self.assertTrue(er['native_path'])
                self.assertEqual(er['guarded_api_count'], 7)
                self.assertLessEqual(er['bytes'], 4096)
                out = root / 'work/native-launch'
                lr = launcher.build(out, kernel, root / 'flat', root / 'cache',
                                    encoded, 0xc0818000, 0xc0820000, native=True,
                                    diagnostic_userland_text=True)
                self.assertEqual(lr['exact_process'], 'mediaserverd')
                self.assertTrue(lr['native_path'])
                self.assertEqual(lr['patch_word_count'], 14)
                self.assertEqual(lr['runtime_guard_count'], 13)
                self.assertFalse(lr['physical_executed'])
                self.assertTrue(lr['diagnostic_only'])
                self.assertFalse(lr['signature_checks_modified'])
                er['native_path'] = False
                (encoded / 'report.json').write_text(json.dumps(er))
                rejected = root / 'work/mixed-mode'
                with self.assertRaisesRegex(ValueError, 'Encoding helper changed'):
                    launcher.build(rejected, kernel, root / 'flat', root / 'cache',
                                   encoded, 0xc0818000, 0xc0820000, native=True,
                                   diagnostic_userland_text=True)
                self.assertFalse(rejected.exists())

    def test_text_installer_requires_explicit_diagnostic_choice(self):
        with self.assertRaisesRegex(ValueError,'explicit diagnostic'):
            launcher.build('missing','missing','missing','missing','missing',
                           0xc0818000,0xc0820000,native=True)


if __name__ == '__main__':
    unittest.main()
