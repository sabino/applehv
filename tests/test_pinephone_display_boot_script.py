"""The fixed-size display guard changes only the intended U-Boot command."""

import hashlib
import importlib.util
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts/build_pinephone_display_boot_script.py"
SPEC = importlib.util.spec_from_file_location("display_boot_script", SCRIPT)
module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(module)


class DisplayBootScriptTest(unittest.TestCase):
    def test_pinned_size_change_preserves_every_other_command(self):
        start = "echo diagnostic\n" + module.OLD_CHECK + "\n"
        command = start + "#" + "x" * (2398 - len(start) - 2) + "\n"
        self.assertEqual(len(command), 2398)
        original = module.legacy_script(command)
        self.assertEqual(len(original), 2470)
        old_hash = module.SOURCE_SHA
        module.SOURCE_SHA = hashlib.sha256(original).hexdigest()
        try:
            with tempfile.TemporaryDirectory(dir=ROOT / "work") as parent:
                source = Path(parent) / "source.scr"
                source.write_bytes(original)
                out = Path(parent) / "out"
                report = module.build(source, out)
                changed = (out / "native.guarded.scr").read_bytes()
                self.assertEqual(len(changed), len(original))
                self.assertEqual(changed[72:].decode(), command.replace(
                    module.OLD_CHECK, module.NEW_CHECK, 1))
                self.assertEqual(report["output_sha256"], hashlib.sha256(changed).hexdigest())
                self.assertEqual(source.read_bytes(), original)
        finally:
            module.SOURCE_SHA = old_hash


if __name__ == "__main__":
    unittest.main()
