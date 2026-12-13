"""The public release check must not report a complete reproduction early."""

import json
from pathlib import Path
import subprocess
import sys
import unittest


ROOT = Path(__file__).resolve().parents[1]


class PublicReleaseGateTests(unittest.TestCase):
    def test_missing_parent_builders_keep_release_incomplete(self):
        chain = json.loads((ROOT / 'specs/public-reproduction-chain.json').read_text())
        result = subprocess.run(
            [sys.executable, 'scripts/check_public_release.py'], cwd=ROOT,
            capture_output=True, text=True,
        )
        report = json.loads(result.stdout)
        if chain['missing_stages']:
            self.assertEqual(result.returncode, 1)
            self.assertEqual(report['status'], 'incomplete')
            self.assertFalse(report['source_chain_declared_complete'])
            self.assertEqual(report['incomplete_stages'],
                             [stage['name'] for stage in chain['missing_stages']])
        else:
            self.assertEqual(result.returncode, 0)
            self.assertTrue(report['source_chain_declared_complete'])


if __name__ == '__main__':
    unittest.main()
