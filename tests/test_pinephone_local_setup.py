"""Check the narrow stock-format, local setup-state transformation."""

from pathlib import Path
import plistlib
import tempfile
import unittest

from scripts.seed_pinephone_local_setup import seed, transform_ark


class LocalSetupStateTest(unittest.TestCase):
    def test_only_the_two_setup_keys_change(self):
        original = {
            '-BrickState': True,
            '-DeviceName': 'iPod',
            '-FirmwareVersion': 'synthetic',
            '-ProtocolVersion': '1',
            '-SBLockdownEverRegisteredKey': False,
            '-SIMStatus': 'synthetic',
        }
        source = plistlib.dumps(original, fmt=plistlib.FMT_XML)
        changed = plistlib.loads(transform_ark(source))
        self.assertEqual(changed['-BrickState'], False)
        self.assertEqual(changed['-iTunesHasConnected'], True)
        for key, value in original.items():
            if key != '-BrickState':
                self.assertEqual(changed[key], value)
        self.assertEqual(set(changed), set(original) | {'-iTunesHasConnected'})

    def test_rejects_other_devices_or_already_set_up_state(self):
        for state in (
                {'-BrickState': True, '-DeviceName': 'iPhone'},
                {'-BrickState': False, '-DeviceName': 'iPod'},
                {'-BrickState': True, '-DeviceName': 'iPod',
                 '-iTunesHasConnected': True},
                {'-BrickState': True, '-DeviceName': 'iPod',
                 '-iTunesHasConnected': 0},
                {'-BrickState': True, '-DeviceName': 'iPod',
                 '-iTunesHasConnected': 1}):
            with self.subTest(state=state):
                with self.assertRaises(ValueError):
                    transform_ark(plistlib.dumps(state))

    def test_refuses_non_volume_input_before_creating_output(self):
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary) / 'not-a-volume.hfs'
            source.write_bytes(b'synthetic')
            output = Path(temporary) / 'output'
            with self.assertRaises(ValueError):
                seed(source, output)
            self.assertFalse(output.exists())


if __name__ == '__main__':
    unittest.main()
