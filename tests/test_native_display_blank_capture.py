"""Use original synthetic frames to check blank-capture classification."""

import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts/check_native_display_blank.py"
SPEC = importlib.util.spec_from_file_location("check_native_display_blank", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class BlankCaptureTest(unittest.TestCase):
    def test_explicit_black_preserves_backing(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            visible = bytes.fromhex("112233ff445566ff")
            black = bytes.fromhex("000000ff") * 2
            def checkpoint(sequence, selected, scanout, default, flags):
                entry = {
                    "sequence": sequence,
                    "selected_surface": selected,
                    "swap_flags": flags,
                    "power_fields": {"0x1c0": "0x1", "0x1c4": "0x1"},
                }
                for key, frame in (("scanout", scanout), ("default", default)):
                    name = f"{sequence}-{key}.raw"
                    (directory / name).write_bytes(frame)
                    entry[key] = name
                    entry[f"{key}_sha256"] = hashlib.sha256(frame).hexdigest()
                return entry
            flags = {"0xc": "0x0", "0x7c": "0x80000007",
                     "0x80": "0x80000007", "0x84": "0xff000000"}
            before = checkpoint(17, "0xc05a3700", visible, visible, {})
            blank = checkpoint(18, "0x0", black, visible, flags)
            report = {"inputs_unchanged": True, "physical_pinephone_executed": False,
                      "gdb_exit_code": 0, "qemu_exit_code": 0,
                      "checkpoints": [before, blank]}
            path = directory / "report.json"
            path.write_text(json.dumps(report))
            result = MODULE.check_capture(path, width=2, height=1)
            self.assertEqual(result["first_null_sequence"], 18)
            self.assertTrue(result["default_backing_preserved"])
            (directory / blank["default"]).write_bytes(black)
            blank["default_sha256"] = hashlib.sha256(black).hexdigest()
            path.write_text(json.dumps(report))
            with self.assertRaisesRegex(ValueError, "backing was not preserved"):
                MODULE.check_capture(path, width=2, height=1)


if __name__ == "__main__":
    unittest.main()
