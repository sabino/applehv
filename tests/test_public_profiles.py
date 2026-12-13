"""The public CLI exposes every historical profile and the accepted default."""

import json
from pathlib import Path
import subprocess
import sys
import unittest


ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / 'scripts/prepare_public.py'


def run(*arguments):
    result = subprocess.run([sys.executable, str(SCRIPT), *arguments],
                            cwd=ROOT, check=True, capture_output=True, text=True)
    return json.loads(result.stdout)


class PublicProfileTests(unittest.TestCase):
    def test_default_and_explicit_choices(self):
        catalog = run('profiles')
        self.assertEqual(catalog['default'], 'iphone-3.1.3')
        names = {item['name'] for item in catalog['profiles']}
        self.assertEqual(names, {'iphone-3.1.3', 'iphone-1.1.4', 'ipod-1.1.4'})
        default = run('plan')
        self.assertEqual(default['profile'], catalog['default'])
        self.assertEqual(default['build'], '7E18')
        for name in names:
            with self.subTest(name=name):
                plan = run('plan', '--profile', name)
                self.assertEqual(plan['profile'], name)
                self.assertEqual(plan['build'], next(item['build'] for item in catalog['profiles']
                                                      if item['name'] == name))
        self.assertEqual([item['name'] for item in catalog['profiles'] if item['default']],
                         [catalog['default']])


if __name__ == '__main__':
    unittest.main()
