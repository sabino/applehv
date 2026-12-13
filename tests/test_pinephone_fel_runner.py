"""FEL control sequencing with synthetic bytes and no USB access."""
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

PATH = Path(__file__).resolve().parents[1] / 'scripts/run_pinephone_fel_probe.py'
SPEC = importlib.util.spec_from_file_location('fel_runner', PATH)
runner = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(runner)


class FelRunnerTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.data = b'original synthetic fixture'
        (self.root / 'fel-led.bin').write_bytes(self.data)
        self.manifest = self.root / 'manifest.json'
        self.meta = dict(schema_version=1, kind='pinephone-a64-fel-led-probe',
                         image_file='fel-led.bin', image_size=len(self.data),
                         image_sha256=hashlib.sha256(self.data).hexdigest(),
                         load_address=0x10000, entry_address=0x10000, max_size=4096)
        self.manifest.write_text(json.dumps(self.meta))
        self.calls = []

    def fake(self, command, **kwargs):
        self.calls.append(command[3])
        if command[3] == 'read':
            Path(command[-1]).write_bytes(self.data)
        return subprocess.CompletedProcess(command, 0, 'AWUSBFEX soc=00001689(A64) 00000001\n', '')

    def test_verified_upload_and_return(self):
        result = runner.execute_probe('/fake/fel', self.manifest, self.root / 'run', self.fake, device='003:009')
        self.assertTrue(result['passed'])
        self.assertTrue(result['fel_responsive_after'])
        self.assertEqual(self.calls, ['version', 'write', 'read', 'execute', 'version'])
        self.assertEqual(result['led_observation'], 'pending')

    def test_wrong_soc_prevents_all_writes(self):
        def wrong(command, **kwargs):
            self.calls.append(command[3])
            return subprocess.CompletedProcess(command, 0, 'AWUSBFEX soc=00001680(H3)\n', '')
        result = runner.execute_probe('/fake/fel', self.manifest, self.root / 'run', wrong, device='003:009')
        self.assertFalse(result['passed'])
        self.assertEqual(self.calls, ['version'])

    def test_readback_mismatch_prevents_execution(self):
        def corrupt(command, **kwargs):
            result = self.fake(command, **kwargs)
            if command[3] == 'read':
                Path(command[-1]).write_bytes(b'corrupt')
            return result
        result = runner.execute_probe('/fake/fel', self.manifest, self.root / 'run', corrupt, device='003:009')
        self.assertFalse(result['passed'])
        self.assertFalse(result['execution_requested'])
        self.assertNotIn('execute', self.calls)

    def test_return_timeout_is_recorded_and_never_retried(self):
        def timeout(command, **kwargs):
            if command[3] == 'version' and 'execute' in self.calls:
                raise subprocess.TimeoutExpired(command, 15)
            return self.fake(command, **kwargs)
        result = runner.execute_probe('/fake/fel', self.manifest, self.root / 'run', timeout, device='003:009')
        self.assertFalse(result['passed'])
        self.assertTrue(result['execution_requested'])
        self.assertFalse(result['fel_responsive_after'])
        self.assertEqual(self.calls.count('execute'), 1)
        self.assertEqual(result['commands'][-1]['outcome'], 'deadline-exceeded')
        self.assertEqual(result['commands'][-1]['device_state'], 'unknown')
        self.assertGreaterEqual(result['commands'][-1]['elapsed_seconds'], 0)
        self.assertTrue((self.root / 'run/report.json').is_file())

    def test_bad_manifest_rejected_before_any_tool(self):
        for key, value in [('load_address', 0x11000), ('entry_address', 0x10004),
                           ('max_size', 8192), ('image_sha256', '0' * 64),
                           ('image_file', '../other.bin')]:
            meta = dict(self.meta, **{key: value})
            self.manifest.write_text(json.dumps(meta))
            with self.assertRaises(ValueError):
                runner.execute_probe('/fake/fel', self.manifest, self.root / 'run', self.fake, device='003:009')
        self.assertEqual(self.calls, [])
        self.assertFalse((self.root / 'run').exists())


if __name__ == '__main__':
    unittest.main()
