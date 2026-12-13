"""Synthetic GPIO ownership/guard/closure tests; no Apple inputs are required."""
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from applehv import ios6_10b500_gpio as gpio
from applehv import ios6_10b500_qemu as base

ROOT = Path(__file__).resolve().parents[1]


class GpioTests(unittest.TestCase):
    def fixture(self):
        data = bytes([0x42]) * (gpio.VTABLE_VIRTUAL - base.VIRTUAL_BASE + gpio.VTABLE_BYTES)
        symbols = {'ios6_gpio_entry': gpio.CODE_VIRTUAL,
                   'ios6_gpio_start': gpio.CODE_VIRTUAL + 4,
                   'gpio_data_end': gpio.DATA_VIRTUAL + 1024}
        return data, symbols, b'\x00\xbf' * 8

    def guards(self, data):
        start = gpio.CODE_VIRTUAL - base.VIRTUAL_BASE
        table = gpio.VTABLE_VIRTUAL - base.VIRTUAL_BASE
        return patch.multiple(gpio,
            CODE_SHA256=base.sha256(data[start:start + gpio.CODE_BYTES]),
            VTABLE_SHA256=base.sha256(data[table:table + gpio.VTABLE_BYTES]))

    def test_exact_frontend_footprint_and_vtable_are_guarded(self):
        data, symbols, code = self.fixture()
        with self.assertRaisesRegex(ValueError, 'exact-10B500'):
            gpio.stage_adapter(data, symbols, code)
        with self.guards(data):
            changed = bytearray(data)
            changed[gpio.CODE_VIRTUAL - base.VIRTUAL_BASE] ^= 1
            with self.assertRaises(ValueError):
                gpio.stage_adapter(bytes(changed), symbols, code)
            changed = bytearray(data)
            changed[gpio.VTABLE_VIRTUAL - base.VIRTUAL_BASE] ^= 1
            with self.assertRaises(ValueError):
                gpio.stage_adapter(bytes(changed), symbols, code)

    def test_replacement_preserves_every_byte_outside_reviewed_methods(self):
        data, symbols, code = self.fixture()
        with self.guards(data):
            result, changes = gpio.stage_adapter(data, symbols, code)
        start = gpio.CODE_VIRTUAL - base.VIRTUAL_BASE
        self.assertEqual(result[:start], data[:start])
        self.assertEqual(result[start + gpio.CODE_BYTES:], data[start + gpio.CODE_BYTES:])
        self.assertEqual(result[start:start + len(code)], code)
        self.assertEqual(result[start + len(code):start + gpio.CODE_BYTES],
                         b'\x00\xde' * ((gpio.CODE_BYTES - len(code)) // 2))
        self.assertEqual(changes[0]['legacy_client_map'], [])
        self.assertFalse(changes[0]['eint_supported'])

    def test_slot_entry_data_overlap_and_thumb_alignment_bounds(self):
        data, symbols, code = self.fixture()
        with self.guards(data):
            for bad in (b'', b'odd', bytes(gpio.CODE_BYTES + 2)):
                with self.assertRaises(ValueError):
                    gpio.stage_adapter(data, symbols, bad)
            for key, value in (('ios6_gpio_entry', gpio.CODE_VIRTUAL + 4),
                               ('ios6_gpio_start', gpio.CODE_VIRTUAL + len(code)),
                               ('gpio_data_end', gpio.DATA_VIRTUAL - 4),
                               ('gpio_data_end', base.MODULE_VIRTUAL + base.MODULE_BYTES + 4)):
                with self.assertRaises(ValueError):
                    gpio.stage_adapter(data, {**symbols, key: value}, code)

    def test_partial_publication_cleanup_duplicate_and_no_fallback(self):
        compiler = shutil.which('clang') or shutil.which('cc')
        self.assertIsNotNone(compiler)
        native = ROOT / 'platform/native/ios6-10b500-gpio'
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'frontend-test'
            subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=undefined,address', '-fno-omit-frame-pointer',
                            '-I', native, ROOT / 'tests/ios6_gpio_frontend_test.c',
                            native / 'frontend.c', '-o', output], check=True,
                           capture_output=True, text=True)
            # The execution sandbox uses ptrace, which LSAN rejects. This
            # static-state test allocates no heap; retain address/UB checks.
            environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=0')
            result = subprocess.run([output], capture_output=True, text=True,
                                    env=environment)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_native_elf_fits_original_executable_slot_and_reserved_context(self):
        spec = importlib.util.spec_from_file_location(
            '_ios6_gpio_test_builder', ROOT / 'scripts/run_ios6_10b500_gpio_qemu.py')
        builder = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(builder)
        # Preserve only hashes/build receipts for the successful synthetic build.
        with tempfile.TemporaryDirectory(prefix='ios6-gpio-test-', dir=ROOT / 'work') as tmp:
            code, symbols, receipt = builder.build(Path(tmp) / 'build')
            self.assertLessEqual(len(code), gpio.CODE_BYTES)
            self.assertEqual(symbols['ios6_gpio_entry'], gpio.CODE_VIRTUAL)
            self.assertEqual(symbols['ctx'], gpio.DATA_VIRTUAL)
            self.assertLessEqual(symbols['gpio_data_end'], base.MODULE_VIRTUAL + base.MODULE_BYTES)
            self.assertFalse(receipt['physical_executed'])
            self.assertFalse(receipt['storage_attached'])
            # Plain NOTYPE linker-script symbols previously generated Thumb
            # BL into these ARM routines. Check the real emitted instructions,
            # including the ARM tail-call veneer, rather than pointer parity.
            text = subprocess.check_output(
                ['llvm-objdump', '-d', '--no-show-raw-insn', Path(tmp) / 'build/gpio.elf'],
                text=True)
            self.assertRegex(text, r'\bblx\s+0x800811d0\b')
            self.assertRegex(text, r'\bblx\s+0x80081380\b')
            self.assertNotRegex(text, r'\bbl\s+0x80081(?:1d0|380)\b')

    def test_shared_pio_preserves_bits_and_rejects_unmodeled_pins(self):
        native = ROOT / 'platform/native/pinephone-xnu-input'
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / 'pio-test'
            subprocess.run(['clang', '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=undefined,address', '-fno-omit-frame-pointer',
                            '-I', native, ROOT / 'tests/a64_pio_test.c',
                            native / 'a64_pio.c', '-o', output], check=True,
                           capture_output=True, text=True)
            result = subprocess.run([output], capture_output=True, text=True,
                                    env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == '__main__':
    unittest.main()
