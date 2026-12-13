"""Clock-only preparation tests using an original synthetic Apple tree."""
import hashlib
from pathlib import Path
import struct
import tempfile
import unittest

from applehv.device_tree import replace_apple_property_bytes
from scripts.prepare_pinephone_timebase import WORK, correct_timebase, run
from tests.test_device_tree import node


def fixture():
    cpu = node((('name', b'cpu0\0'), ('device_type', b'cpu\0'),
                ('timebase-frequency', struct.pack('<I', 62500000)),
                ('fixed-frequency', struct.pack('<I', 24000000))))
    return node((('name', b'device-tree\0'), ('opaque', b'\xaa\x00\x55')),
                (node((('name', b'cpus\0'),), (cpu,)),))


class PinephoneTimebaseTest(unittest.TestCase):
    def test_clock_only_and_reversible(self):
        original = fixture()
        changed = correct_timebase(original, 62500000, 24000000)
        self.assertNotEqual(changed, original)
        self.assertEqual(len(changed), len(original))
        restored = replace_apple_property_bytes(
            changed, ('device-tree', 'cpus', 'cpu0'), 'timebase-frequency',
            struct.pack('<I', 62500000))
        self.assertEqual(restored, original)
        for expected, measured in ((6000000, 24000000), (62500000, 0),
                                   (62500000, -1), (62500000, 1 << 32)):
            with self.subTest(expected=expected, measured=measured):
                with self.assertRaises(ValueError):
                    correct_timebase(original, expected, measured)

    def test_hash_gate_evidence_and_no_overwrite(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temporary:
            base = Path(temporary)
            source, evidence, out = base / 'source', base / 'measurement', base / 'out'
            original = fixture()
            source.write_bytes(original)
            evidence.write_text('synthetic counter measurement: 24000000 Hz\n')
            digest = hashlib.sha256(original).hexdigest()
            with self.assertRaises(ValueError):
                run(source, '0' * 64, 62500000, 24000000, evidence, out)
            self.assertFalse(out.exists())
            report = run(source, digest, 62500000, 24000000, evidence, out)
            self.assertFalse(report['physical_executed'])
            self.assertFalse(report['device_written'])
            self.assertEqual(source.read_bytes(), original)
            self.assertEqual(hashlib.sha256((out / 'device-tree.bin').read_bytes())
                             .hexdigest(), report['derived_tree_sha256'])
            with self.assertRaises(FileExistsError):
                run(source, digest, 62500000, 24000000, evidence, out)
            evidence.write_bytes(b'')
            with self.assertRaises(ValueError):
                run(source, digest, 62500000, 24000000, evidence, base / 'bad')


if __name__ == '__main__':
    unittest.main()
