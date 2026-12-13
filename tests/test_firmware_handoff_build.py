"""Original snapshot cross-build and early-recovery contract, no hardware."""
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path
import unittest
from scripts.build_pinephone_handoff_snapshot import build, ROOT
from scripts.run_arm64_boot_probe import validate_image


@unittest.skipUnless(all(shutil.which(x) for x in ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy', 'llvm-objdump')), 'ARM64 tools unavailable')
class HandoffBuildTests(unittest.TestCase):
    def test_deterministic_image_arms_watchdog_before_stack_and_refuses_overwrite(self):
        (ROOT / 'work').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='handoff-build-fixture-', dir=ROOT / 'work') as tmp:
            out = Path(tmp) / 'a'; r = build(out); s = build(Path(tmp) / 'b')
            self.assertEqual(r['image_sha256'], s['image_sha256'])
            image = (out / 'Image').read_bytes(); self.assertTrue(validate_image(image))
            symbols = {p[2]: int(p[0], 16) for line in subprocess.check_output(
                ['llvm-nm', '-an', out / 'snapshot.elf'], text=True).splitlines()
                if len(p := line.split()) == 3}
            branch = struct.unpack_from('<I', image)[0]
            self.assertEqual(branch & 0xfc000000, 0x14000000)
            self.assertEqual(r['load_address'], '0x40080000')
            self.assertEqual(symbols['_image_start'], 0x40080000)
            self.assertEqual(0x40080000 + (branch & 0x3ffffff) * 4, symbols['ahv_trial_watchdog_entry'])
            dis = (out / 'disassembly.txt').read_text()
            watchdog = dis.split('<ahv_trial_watchdog_entry>:')[1]
            self.assertIn('str', watchdog); self.assertIn('<ahv_trial_initializer_resume>', watchdog)
            self.assertFalse(r['pmic_register_writes']); self.assertFalse(r['clock_reset_mux_writes'])
            before = image
            with self.assertRaises(ValueError): build(out)
            self.assertEqual((out / 'Image').read_bytes(), before)
            with self.assertRaises(ValueError): build(Path(tmp).parent.parent / 'outside-work-test')
