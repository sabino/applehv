"""Trial timing must preserve pixels, ownership and 64-bit elapsed values."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from applehv.display_bindings import emit_display_layout
from applehv.native_bindings import select_bindings

ROOT = Path(__file__).resolve().parents[1]
DISPLAY = ROOT / 'platform/native/pinephone-xnu-display'


class DisplayTimingTest(unittest.TestCase):
    def test_elapsed_buckets_pixels_changes_and_bounded_logging(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('host compiler unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary)
            # Instrument only the existing fixture's no-op logger; callbacks,
            # pixels and ownership assertions remain the established fixture.
            fixture = (ROOT / 'tests/native_display_console_handoff_test.c').read_text()
            old = '    (void)format;\n    return 0;\n'
            self.assertEqual(fixture.count(old), 1)
            fixture = fixture.replace(old,
                '    va_list arguments;\n    va_start(arguments, format);\n'
                '    int result = capture_timing_log(format, arguments);\n'
                '    va_end(arguments);\n    return result;\n')
            fixture = fixture.replace('../platform/native/pinephone-xnu-display/service.h',
                                      str(DISPLAY / 'service.h'))
            (out / 'timing_fixture.h').write_text(fixture)
            for panel in (False, True):
                for digest in (
                    '82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f',
                    'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9',
                ):
                    with self.subTest(panel=panel, kernel=digest):
                        (out / 'test_display_layout.h').write_text(
                            emit_display_layout(select_bindings(digest),
                                                'test_display_layout'))
                        executable = out / 'timing-test'
                        subprocess.run([
                            compiler, '-fno-pie', '-no-pie', '-std=c11', '-O1',
                            '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined',
                            '-DAHV_DISPLAY_PERF=1', '-DAHV_DISPLAY_LAYOUT_TEST',
                            *(['-DAHV_PANEL_TEST'] if panel else []),
                            '-I', str(out), str(ROOT / 'tests/native_display_timing_test.c'),
                            str(DISPLAY / 'display.c'), '-o', str(executable),
                        ], check=True, cwd=ROOT, capture_output=True, text=True)
                        result = subprocess.run([str(executable)], check=True,
                                                capture_output=True, text=True)
                        self.assertIn('native_display_timing_test: PASS', result.stdout)
                        self.assertEqual(result.stderr, '')

    def test_disabled_native_object_is_identical_and_enabled_needs_no_runtime(self):
        if not shutil.which('clang'):
            self.skipTest('clang unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary)
            flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                     '-mthumb', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                     '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                     '-fno-pic', '-fno-vectorize', '-fno-slp-vectorize', '-O2',
                     '-Wall', '-Wextra', '-Werror', '-I', str(DISPLAY)]
            for name, defines in (('default', []), ('disabled', ['-DAHV_DISPLAY_PERF=0']),
                                  ('enabled', ['-DAHV_DISPLAY_PERF=1'])):
                subprocess.run(['clang', *flags, *defines, '-c', str(DISPLAY / 'service.c'),
                                '-o', str(out / (name + '.o'))],
                               check=True, capture_output=True, text=True)
            self.assertEqual((out / 'default.o').read_bytes(),
                             (out / 'disabled.o').read_bytes())
            symbols = subprocess.check_output(['llvm-nm', '-u', str(out / 'enabled.o')],
                                              text=True)
            self.assertNotIn('__aeabi', symbols)
            self.assertNotIn('ahv_display_perf_test_counter', symbols)


if __name__ == '__main__':
    unittest.main()
