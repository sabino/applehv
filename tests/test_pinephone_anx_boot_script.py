"""The ANX GPIO commands must fit the selector's exact legacy script size."""

from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from scripts import build_pinephone_anx_boot_script as builder


class AnxBootScriptTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=builder.ROOT / 'work')
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        prefix = ('echo AppleHV XNU boot attempt\n'
                  'if fatload mmc 1:3 0x40080000 /native/initializer.bin; then true; fi\n')
        suffix = ('echo Entering XNU\nsetenv bootargs\n'
                  'echo AppleHV continuing XNU without watchdog       \n'
                  'booti 0x40080000 - 0x4fa00000\n')
        filler = '# ' + ' ' * (2398 - len(prefix) - len(suffix) - 3) + '\n'
        command = prefix + filler + suffix
        self.assertEqual(len(command), 2398)
        self.source = self.base / 'source.scr'
        self.source.write_bytes(builder.legacy_script(command))

    def test_exact_size_crc_and_gpio_order(self):
        with patch.object(builder, 'SOURCE_SHA', builder.sha(self.source.read_bytes())):
            result = builder.build(self.source, self.base / 'output')
        image = (self.base / 'output/native.guarded.scr').read_bytes()
        command = image[72:].decode()
        self.assertEqual(result['script_bytes'], 2470)
        self.assertEqual(len(command), 2398)
        self.assertLess(command.index(builder.GPIO_COMMAND), command.index('fatload'))
        self.assertIn('gpio set 106 && gpio clear 102 && gpio clear 105 && '
                      'gpio clear 107 || exit 1', command)
        self.assertEqual(builder.legacy_script(command), image)

    def test_bad_source_hash_or_crc_rejected(self):
        with self.assertRaises(ValueError):
            builder.build(self.source, self.base / 'wrong-hash')
        damaged = bytearray(self.source.read_bytes())
        damaged[80] ^= 1
        self.source.write_bytes(damaged)
        with patch.object(builder, 'SOURCE_SHA', builder.sha(damaged)):
            with self.assertRaisesRegex(ValueError, 'CRC mismatch'):
                builder.build(self.source, self.base / 'wrong-crc')


if __name__ == '__main__':
    unittest.main()
