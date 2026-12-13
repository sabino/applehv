"""The native input module may extend only through an empty timer page."""

import unittest
import hashlib
import json
import tempfile
from types import SimpleNamespace
from pathlib import Path
from unittest.mock import patch
from scripts import build_pinephone_xnu_native_buttons as builder

from scripts.build_pinephone_xnu_native_buttons import (
    INPUT_LIMIT, INPUT_START, TIMER_BASE, Z2_SETUP_PROLOGUE,
    Z2_SETUP_VA, patch_z2_setup_hook, validate_empty_timer_region)
from scripts import patch_pinephone_xnu_watchdog_irq as watchdog


class NativeInputTimerSlotTests(unittest.TestCase):
    def test_battery_rejects_profile_without_rsb(self):
        with self.assertRaisesRegex(ValueError, "phone RSB profile"):
            builder.build(SimpleNamespace(native_battery=True, profile="qemu"))

    def test_extended_slot_reaches_only_to_end_of_timer_image(self):
        self.assertEqual(INPUT_LIMIT - TIMER_BASE, 0x10000)
        self.assertEqual((watchdog.INPUT_START, watchdog.INPUT_LIMIT),
                         (INPUT_START, INPUT_LIMIT))
        timer = bytearray(0x10000)
        begin = INPUT_START - TIMER_BASE
        validate_empty_timer_region(timer, begin, INPUT_LIMIT - TIMER_BASE)
        timer[0xC000] = 1
        with self.assertRaisesRegex(ValueError, "not empty"):
            validate_empty_timer_region(timer, begin, INPUT_LIMIT - TIMER_BASE)
        timer[0xC000] = 0
        with self.assertRaisesRegex(ValueError, "not empty"):
            validate_empty_timer_region(timer, begin, 0x10001)

    def test_z2_source_hook_checks_prologue_and_arm_target(self):
        kernel = bytearray(Z2_SETUP_VA - 0xC0000000 + 8)
        slot = Z2_SETUP_VA - 0xC0000000
        kernel[slot:slot + 8] = Z2_SETUP_PROLOGUE
        with self.assertRaisesRegex(ValueError, "outside"):
            patch_z2_setup_hook(kernel, INPUT_START | 1)
        self.assertEqual(kernel[slot:slot + 8], Z2_SETUP_PROLOGUE)
        patch_z2_setup_hook(kernel, INPUT_START)
        self.assertEqual(kernel[slot:slot + 8],
                         bytes.fromhex("04f01fe5") +
                         INPUT_START.to_bytes(4, "little"))
        with self.assertRaisesRegex(ValueError, "prologue differs"):
            patch_z2_setup_hook(kernel, INPUT_START)


    def test_battery_binding_rejects_changed_or_truncated_code(self):
        kernel = bytearray(96)
        kernel[32:48] = bytes(range(16))
        pins = {'entry_prefix_bytes':16, 'sha256_by_arm_even_address':
                {'0xc0000020':hashlib.sha256(kernel[32:48]).hexdigest()}}
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'specs/guest').mkdir(parents=True)
            (root / 'specs/guest/4a102-power-source-bindings.json').write_text(json.dumps(pins))
            with patch.object(builder, 'ROOT', root):
                builder.validate_battery_bindings(kernel)
                kernel[32] ^= 1
                with self.assertRaisesRegex(ValueError, 'binding prefix differs'):
                    builder.validate_battery_bindings(kernel)
                with self.assertRaisesRegex(ValueError, 'binding prefix differs'):
                    builder.validate_battery_bindings(kernel[:40])

if __name__ == "__main__":
    unittest.main()
