"""Synthetic-only coverage of the handoff's optional grayscale splash."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

from scripts.build_pinephone_uboot_bundle import legacy_script
from scripts.prepare_pinephone_handoff_logo import patch_selector_compatible_script


class HandoffLogoTests(unittest.TestCase):
    def test_recovery_selector_accepts_logo_script_size(self):
        marker = 'echo Entering XNU\n'
        padded_echo = 'echo AppleHV continuing XNU without watchdog' + ' ' * 68 + '\n'
        body = marker + padded_echo
        body += ' ' * (2398 - len(body))
        original = legacy_script(body)
        self.assertEqual(len(original), 2470)

        command, patched = patch_selector_compatible_script(original)
        self.assertEqual(len(patched), 2470)
        self.assertIn('fatload mmc 1:3 0x43008000 /native/applelogo-grey.bin 0x3c00\n', command)
        self.assertIn('echo AppleHV continuing XNU without watchdog', command)
        self.assertEqual(command.count('echo Entering XNU\n'), 1)

    def test_pixels_guards_and_rejected_inputs(self):
        source = r'''
#include "logo.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const uint32_t n = 720 * 1440;
    uint32_t *memory = malloc((n + 8) * sizeof(uint32_t));
    assert(memory);
    memset(memory, 0xa5, (n + 8) * sizeof(uint32_t));
    uint32_t *fb = memory + 4;
    uint8_t logo[96 * 160];
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < sizeof(logo); ++i) {
        logo[i] = (uint8_t)(i * 37 + 5);
        hash = (hash ^ logo[i]) * 16777619u;
    }
    assert(!draw_boot_logo(NULL, 720, 1440, 2880, n * 4, logo, hash));
    assert(!draw_boot_logo(fb, 720, 1440, 2880, n * 4, NULL, hash));
    assert(!draw_boot_logo(fb, 719, 1440, 2880, n * 4, logo, hash));
    assert(!draw_boot_logo(fb, 720, 1439, 2880, n * 4, logo, hash));
    assert(!draw_boot_logo(fb, 720, 1440, 2884, n * 4, logo, hash));
    assert(!draw_boot_logo(fb, 720, 1440, 2880, n * 4 - 1, logo, hash));
    assert(!draw_boot_logo(fb, 720, 1440, 2880, n * 4, logo, hash ^ 1));
    for (uint32_t i = 0; i < n + 8; ++i) assert(memory[i] == 0xa5a5a5a5u);
    assert(draw_boot_logo(fb, 720, 1440, 2880, n * 4, logo, hash));
    for (uint32_t i = 0; i < 4; ++i) {
        assert(memory[i] == 0xa5a5a5a5u);
        assert(memory[n + 4 + i] == 0xa5a5a5a5u);
    }
    for (uint32_t y = 0; y < 1440; ++y)
        for (uint32_t x = 0; x < 720; ++x) {
            uint32_t g = 0;
            if (y >= 560 && y < 880 && x >= 264 && x < 456)
                g = logo[((y - 560) / 2) * 96 + (x - 264) / 2];
            assert(fb[y * 720 + x] == (0xff000000u | g * 0x010101u));
        }
    free(memory);
    return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix='ahv-logo-host-') as temp:
            path = Path(temp)
            (path / 'test.c').write_text(source)
            subprocess.run(['cc', '-std=c17', '-O2', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=undefined', '-I', str(ROOT / 'platform/baremetal/pinephone-a32-kernel-handoff'),
                            str(path / 'test.c'), '-o', str(path / 'test')],
                           check=True, capture_output=True)
            subprocess.run([str(path / 'test')], check=True, capture_output=True)


if __name__ == '__main__':
    unittest.main()
