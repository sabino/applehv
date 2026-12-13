import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location(
    'repo_audit', Path(__file__).resolve().parents[1] / 'scripts/audit_repo.py')
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


class AuditTraversalTests(unittest.TestCase):
    def test_same_exclusions_and_nested_source_build_directory(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            paths = ['README.md', 'src/code.c', 'src/build/helper.py',
                     'work/private.bin', 'vendor/third_party.c',
                     'src/.git/config', 'build-debug/app.bin',
                     'src/package.egg-info/metadata', 'src/__pycache__/cache.pyc']
            for relative in paths:
                p = root / relative
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text('original synthetic fixture')
            actual = {str(p.relative_to(root)) for p in audit.candidates(root)}
            self.assertEqual(actual, {'README.md', 'src/code.c', 'src/build/helper.py'})

    def test_skipped_directory_is_pruned_before_descent(self):
        root = Path('/synthetic-audit-root')
        def walk(_):
            subdirs = ['work', 'vendor', '.git', 'build-debug', 'src']
            yield str(root), subdirs, []
            self.assertEqual(subdirs, ['src'])
            yield str(root / 'src'), [], []
        with patch.object(audit.os, 'walk', side_effect=walk):
            self.assertEqual(list(audit.candidates(root)), [])
