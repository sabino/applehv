"""Card staging safeguards on original synthetic files, never a block device."""
import importlib.util
import gzip
from pathlib import Path
import struct
import tempfile
import unittest

path = Path(__file__).resolve().parents[1] / 'scripts/stage_pinephone_probe.py'
spec = importlib.util.spec_from_file_location('stage_pinephone_probe', path)
stage = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stage)


class StagePinephoneProbeTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.card = self.root / 'card'
        self.card.mkdir()
        (self.card / 'boot.scr').write_bytes(b'load /Image.gz\nbooti ${kernel_addr_r} - ${fdt_addr_r}')
        (self.card / 'Image.gz').write_bytes(b'original kernel')
        (self.card / 'initramfs.gz').write_bytes(b'original initramfs')
        (self.card / 'sun50i-a64-pinephone-1.2.dtb').write_bytes(
            bytes.fromhex('d00dfeed') + bytes(36) + b'pine64,pinephone-1.2\0')
        image = bytearray(80)
        struct.pack_into('<QQQ', image, 8, 0x80000, 80, 8)
        image[56:60] = b'ARM\x64'
        self.image = self.root / 'Image'
        self.image.write_bytes(image)

    def test_stage_preserves_original_and_refuses_repeat(self):
        result = stage.stage(self.card, self.image, self.root / 'backup')
        self.assertTrue(result['staged'])
        self.assertEqual((self.card / 'Image.jumpdrive.gz').read_bytes(), b'original kernel')
        self.assertEqual((self.root / 'backup' / 'Image.gz').read_bytes(), b'original kernel')
        with self.assertRaises(ValueError):
            stage.stage(self.card, self.image, self.root / 'backup2')

    def test_update_preserves_jumpdrive_and_checks_current_hash(self):
        first = stage.stage(self.card, self.image, self.root / 'backup')
        newer = bytearray(self.image.read_bytes())
        newer[64] = 7
        self.image.write_bytes(newer)
        with self.assertRaises(ValueError):
            stage.update(self.card, self.image, self.root / 'bad-backup', '0' * 64)
        self.assertFalse((self.root / 'bad-backup').exists())
        result = stage.update(self.card, self.image, self.root / 'update-backup',
                              first['staged_gzip_sha256'])
        self.assertTrue(result['updated'])
        self.assertEqual((self.card / 'Image.jumpdrive.gz').read_bytes(), b'original kernel')
        self.assertEqual((self.root / 'update-backup' / 'Image.jumpdrive.gz').read_bytes(),
                         b'original kernel')

    def test_rejects_wrong_boot_script_before_writing(self):
        (self.card / 'boot.scr').write_bytes(b'boot something else')
        with self.assertRaises(ValueError):
            stage.stage(self.card, self.image, self.root / 'backup')
        self.assertFalse((self.root / 'backup').exists())

    def prepare_restore(self):
        original_image = bytearray(self.image.read_bytes())
        original_image[64] = 42
        original = gzip.compress(original_image, mtime=0)
        (self.card / 'Image.gz').write_bytes(original)
        first = stage.stage(self.card, self.image, self.root / 'backup')
        return first['staged_gzip_sha256'], stage.digest(self.card / 'Image.jumpdrive.gz')

    def test_restore_preserves_boot_files_and_current_backup(self):
        current, original = self.prepare_restore()
        self.assertNotEqual(current, original)
        before = {p.name: p.read_bytes() for p in self.card.iterdir()}
        result = stage.restore(self.card, self.root / 'restore', current, original)
        self.assertTrue(result['restored'])
        self.assertEqual((self.card / 'Image.gz').read_bytes(), before['Image.jumpdrive.gz'])
        for name, data in before.items():
            self.assertEqual((self.root / 'restore' / name).read_bytes(), data)
            if name != 'Image.gz':
                self.assertEqual((self.card / name).read_bytes(), data)
        with self.assertRaises(FileExistsError):
            stage.restore(self.card, self.root / 'restore', original, original)

    def test_restore_rejects_wrong_hashes_without_card_changes(self):
        current, original = self.prepare_restore()
        before = {p.name: p.read_bytes() for p in self.card.iterdir()}
        for a, b in [('0' * 64, original), (current, '0' * 64)]:
            with self.assertRaises(ValueError):
                stage.restore(self.card, self.root / 'restore', a, b)
        self.assertFalse((self.root / 'restore').exists())
        self.assertEqual(before, {p.name: p.read_bytes() for p in self.card.iterdir()})

    def test_restore_rejects_corrupt_saved_image_and_on_card_backup(self):
        current, original = self.prepare_restore()
        with self.assertRaises(ValueError):
            stage.restore(self.card, self.card / 'backup', current, original)
        saved = self.card / 'Image.jumpdrive.gz'
        for data in [b'not gzip', gzip.compress(b'not an ARM64 Image')]:
            saved.write_bytes(data)
            with self.assertRaises(ValueError):
                stage.restore(self.card, self.root / 'restore', current, stage.digest(saved))
        self.assertFalse((self.root / 'restore').exists())


if __name__ == '__main__':
    unittest.main()
