"""The selector-sized logo script retains its load guards and UART output."""

import hashlib
import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
SPEC = importlib.util.spec_from_file_location(
    "logo_boot_script", ROOT / "scripts/build_pinephone_logo_boot_script.py")
module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(module)


def source_command():
    lines = ["echo AppleHV XNU", "# ANX"]
    for name in ("initializer", "kernel", "device-tree", "bootargs", "storage",
                 "display", "audio", "console", "timer", "board DTB"):
        size = "206c" if name == "display" else "100"
        lines.append(
            'if fatload mmc 1:3 0x40080000 /native/x; then '
            'if test "${filesize}" != "%s"; then echo Wrong size %s; '
            'exit 1; fi; else echo Cannot load %s; exit 1; fi' %
            (size, name, name))
    lines += ["setenv bootargs", "booti 0x40080000 - 0x4fa00000"]
    command = "\n".join(lines) + "\n"
    assert len(command) < module.BODY_BYTES
    return command.replace("booti 0x40080000",
                           " " * (module.BODY_BYTES - len(command)) +
                           "booti 0x40080000")


class LogoBootScriptTest(unittest.TestCase):
    def test_roundtrip_preserves_guards_and_fixed_selector_size(self):
        source = module.legacy_script(source_command())
        logo = bytes([0x5a]) * module.LOGO_BYTES
        old_script, old_logo = module.SCRIPT_SHA, module.LOGO_SHA
        module.SCRIPT_SHA = hashlib.sha256(source).hexdigest()
        module.LOGO_SHA = hashlib.sha256(logo).hexdigest()
        try:
            with tempfile.TemporaryDirectory(dir=ROOT / "work") as parent:
                parent = Path(parent)
                source_path, logo_path = parent / "input.scr", parent / "logo.bin"
                source_path.write_bytes(source)
                logo_path.write_bytes(logo)
                output = parent / "out"
                report = module.build(source_path, logo_path, output)
                result = (output / "native.guarded.scr").read_bytes()
                command = module.command_from_script(result)
                self.assertEqual(len(result), 2470)
                self.assertTrue(command.startswith(
                    "setenv stdout serial\nsetenv stderr serial\n"))
                self.assertEqual(command.count(module.LOGO_LOAD), 1)
                self.assertEqual(command.count('if test "${filesize}" != "100"'), 9)
                self.assertEqual(command.count('if test "${filesize}" != "206c"'), 1)
                self.assertEqual(command.count("echo size:"), 10)
                self.assertEqual(command.count("echo load:"), 10)
                self.assertEqual(source_path.read_bytes(), source)
                self.assertEqual(report["output_sha256"],
                                 hashlib.sha256(result).hexdigest())
                fade_output = parent / "fade"
                fade = module.build(source_path, logo_path, fade_output,
                                    display_bytes=0x20e0)
                fade_command = module.command_from_script(
                    (fade_output / "native.guarded.scr").read_bytes())
                self.assertEqual(fade["display_bytes"], 0x20e0)
                self.assertEqual(fade_command.count(
                    'if test "${filesize}" != "20e0"'), 1)
                self.assertEqual(fade_command.count("echo size:"), 10)
                with self.assertRaises(ValueError):
                    module.build(source_path, logo_path, output)
                logo_path.write_bytes(logo[:-1])
                with self.assertRaises(ValueError):
                    module.build(source_path, logo_path, parent / "bad-logo")
        finally:
            module.SCRIPT_SHA, module.LOGO_SHA = old_script, old_logo


if __name__ == "__main__":
    unittest.main()
