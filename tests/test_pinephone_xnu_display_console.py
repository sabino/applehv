"""Host-test the display service's console-ownership transition."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.display_bindings import emit_display_layout
from applehv.native_bindings import select_bindings


ROOT = Path(__file__).resolve().parents[1]


class DisplayConsoleOwnershipTest(unittest.TestCase):
    def test_default_surface_claim_order_and_stop_restore(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('host C compiler unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            temporary = Path(temporary)
            multilib_probe = temporary / 'host32-probe'
            probe = subprocess.run([
                compiler, '-m32', '-x', 'c', '-', '-o', str(multilib_probe),
            ], input='int main(void) { return 0; }\n',
               capture_output=True, text=True, cwd=ROOT)
            host_flags = ['-m32']
            if probe.returncode != 0:
                # Static fixture storage stays below 4 GiB in a non-PIE binary.
                # This keeps the explicit 32-bit firmware fields testable on
                # hosts without a multilib C runtime.
                host_flags = ['-fno-pie', '-no-pie']
            else:
                probe_run = subprocess.run(
                    [str(multilib_probe)], capture_output=True, text=True,
                )
                if probe_run.returncode != 0:
                    host_flags = ['-fno-pie', '-no-pie']

            profiles = (None,
                select_bindings('82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f'),
                select_bindings('f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9'))
            for panel, profile in ((p, b) for p in (False, True) for b in profiles):
                with self.subTest(panel=panel, build=profile['build'] if profile else 'default'):
                    if profile:
                        (temporary / 'test_display_layout.h').write_text(
                            emit_display_layout(profile, 'test_display_layout'))
                    executable = temporary / ('panel-test' if panel else
                                              'console-handoff-test')
                    subprocess.run([
                        compiler,
                        *host_flags, '-std=c11', '-O0', '-Wall', '-Wextra', '-Werror',
                        '-ffunction-sections', '-fdata-sections',
                        *(['-DAHV_PANEL_TEST'] if panel else []),
                        *(['-DAHV_DISPLAY_LAYOUT_TEST', '-I', str(temporary)] if profile else []),
                        str(ROOT / 'tests/native_display_console_handoff_test.c'),
                        str(ROOT / 'platform/native/pinephone-xnu-display/service.c'),
                        str(ROOT / 'platform/native/pinephone-xnu-display/display.c'),
                        '-Wl,--gc-sections', '-o', str(executable),
                    ], check=True, cwd=ROOT)
                    result = subprocess.run(
                        [str(executable)], check=True,
                        capture_output=True, text=True,
                    )
                    self.assertIn('native_display_console_handoff_test: PASS',
                                  result.stdout)


if __name__ == '__main__':
    unittest.main()
