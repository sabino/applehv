"""Synthetic profile fixtures verify source-only boot-script composition."""

import json
from pathlib import Path
import tempfile
import unittest

from applehv.uboot_guard import crc32_guard, guarded_boot, pinephone_production_handoff
from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.compose_public_daily_profile import compose, sha
from scripts.compose_public_production_profile import compose_313


def make_parent(root: Path, code: str, production: bool = False) -> Path:
    parent = root / 'source'
    parent.mkdir()
    payload = parent / 'payload.bin'
    payload.write_bytes(b'SYNTHETIC-OLD')
    path = '/profiles/source/payload.bin'
    load = [f'fatload mmc 1:3 0x50000000 {path}',
            f'test "${{filesize}}" = "{payload.stat().st_size:x}"',
            crc32_guard(0x50000000, payload.read_bytes())]
    steps = [f'echo synthetic-{number}' for number in range(48 if production else 36)] + load
    if production:
        steps[5] = 'mw.l 0x01c20cb4 0 && mw.l 0x01c20cb8 0'
    else:
        steps += pinephone_production_handoff()
    command = guarded_boot(steps)
    (parent / 'native.guarded.cmd').write_text(command)
    (parent / 'native.guarded.scr').write_bytes(legacy_script(command))
    files = [{'name': item.name, 'bytes': item.stat().st_size, 'sha256': sha(item)}
             for item in sorted(parent.iterdir())]
    manifest = {
        'profile': 'source', 'build': '7E18' if production else '4A102',
        'normal_profile': True, 'explicit_trial': False,
        'physical_writes_enabled': True, 'files': files,
        'loaders': [{'name': 'payload.bin', 'address': '0x50000000', 'path': path,
                     'bytes': payload.stat().st_size, 'sha256': sha(payload)}],
    }
    if production:
        manifest.update(trigger_polls=0, timed_watchdog=False,
                        allocator_frontier='0x50900000',
                        kernel_ram_word_checks=[], initializer_ram_word_checks=[])
    (parent / 'manifest.json').write_text(json.dumps(manifest))
    return parent


class PublicProfileCompositionTests(unittest.TestCase):
    def test_daily_replacement_updates_guards_and_leaves_parent_intact(self):
        with tempfile.TemporaryDirectory(dir='/tmp') as directory:
            root = Path(directory)
            parent = make_parent(root, 'n45ap')
            replacement = root / 'replacement.bin'
            replacement.write_bytes(b'SYNTHETIC-NEW-LONGER')
            before = sha(parent / 'native.guarded.scr')
            out = root / 'daily'
            result = compose('n45ap', parent, {'payload.bin': replacement}, out,
                             sha(parent / 'manifest.json'))
            self.assertEqual(sha(parent / 'native.guarded.scr'), before)
            command = (out / 'native.guarded.cmd').read_text()
            self.assertIn('/profiles/daily/payload.bin', command)
            self.assertIn(crc32_guard(0x50000000, replacement.read_bytes()), command)
            self.assertNotIn('/profiles/source/', command)
            self.assertEqual(result['files']['payload.bin'], sha(replacement))
            with self.assertRaises(ValueError):
                compose('n45ap', parent, {}, root / 'wrong', '0' * 64)
            self.assertFalse((root / 'wrong').exists())

    def test_313_production_removes_trial_watchdog_step(self):
        with tempfile.TemporaryDirectory(dir='/tmp') as directory:
            root = Path(directory)
            parent = make_parent(root, 'iphone313', production=True)
            out = root / 'production'
            compose_313(parent, sha(parent / 'manifest.json'), out)
            command = (out / 'native.guarded.cmd').read_text()
            self.assertNotIn('mw.l 0x01c20cb4 0 && mw.l 0x01c20cb8 0', command)
            self.assertIn('mw.b 0x50840000 0 0xc0000', command)
            self.assertIn('/profiles/production/payload.bin', command)
            self.assertEqual(sha(out / 'payload.bin'), sha(parent / 'payload.bin'))


if __name__ == '__main__':
    unittest.main()
