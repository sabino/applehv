"""Original synthetic PMGR guard/policy/closure tests; no Apple input required."""
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from applehv import ios6_10b500_pmgr as pmgr
from applehv import ios6_10b500_qemu as base

ROOT = Path(__file__).resolve().parents[1]


class PmgrTests(unittest.TestCase):
    def fixture(self):
        data = bytes([0x42]) * (pmgr.VTABLE_VIRTUAL - base.VIRTUAL_BASE + pmgr.VTABLE_BYTES)
        symbols = {name: pmgr.CODE_VIRTUAL + 4 for name in pmgr.NATIVE_FUNCTIONS}
        symbols.update(ios6_pmgr_entry=pmgr.CODE_VIRTUAL, ctx=pmgr.DATA_VIRTUAL,
                       pmgr_data_end=pmgr.DATA_VIRTUAL + 1200)
        return data, symbols, b'\x00\xbf' * 16

    def guards(self, data):
        start = pmgr.CODE_VIRTUAL - base.VIRTUAL_BASE
        table = pmgr.VTABLE_VIRTUAL - base.VIRTUAL_BASE
        return patch.multiple(pmgr,
            CODE_SHA256=base.sha256(data[start:start + pmgr.CODE_BYTES]),
            VTABLE_SHA256=base.sha256(data[table:table + pmgr.VTABLE_BYTES]))

    def test_original_span_and_vtable_must_match_independently(self):
        data, symbols, code = self.fixture()
        with self.assertRaisesRegex(ValueError, 'exact-10B500'):
            pmgr.stage_adapter(data, symbols, code)
        with self.guards(data):
            for a in (pmgr.CODE_VIRTUAL, pmgr.VTABLE_VIRTUAL):
                changed = bytearray(data)
                changed[a - base.VIRTUAL_BASE] ^= 1
                with self.assertRaises(ValueError):
                    pmgr.stage_adapter(bytes(changed), symbols, code)

    def test_all_unrelated_bytes_and_trapped_unused_padding(self):
        data, symbols, code = self.fixture()
        with self.guards(data):
            result, changes = pmgr.stage_adapter(data, symbols, code)
        start = pmgr.CODE_VIRTUAL - base.VIRTUAL_BASE
        self.assertEqual(result[:start], data[:start])
        self.assertEqual(result[start + pmgr.CODE_BYTES:], data[start + pmgr.CODE_BYTES:])
        self.assertEqual(result[start:start + len(code)], code)
        self.assertEqual(result[start + len(code):start + pmgr.CODE_BYTES],
                         b'\x00\xde' * ((pmgr.CODE_BYTES - len(code)) // 2))
        self.assertFalse(changes[0]['clock_rates_supplied'])
        self.assertFalse(changes[0]['extra_wfi'])
        self.assertEqual(changes[0]['hardware_management_admitted'], [])

    def test_every_method_context_entry_and_alignment_is_bounded(self):
        data, symbols, code = self.fixture()
        with self.guards(data):
            for bad in (b'', b'odd', bytes(pmgr.CODE_BYTES + 2)):
                with self.assertRaises(ValueError):
                    pmgr.stage_adapter(data, symbols, bad)
            for name in pmgr.NATIVE_FUNCTIONS:
                with self.assertRaises(ValueError):
                    pmgr.stage_adapter(data, {**symbols, name: pmgr.CODE_VIRTUAL + len(code)}, code)
            for name, value in (('ios6_pmgr_entry', pmgr.CODE_VIRTUAL + 2),
                                ('ctx', pmgr.DATA_VIRTUAL - 4),
                                ('pmgr_data_end', pmgr.DATA_VIRTUAL),
                                ('pmgr_data_end', base.MODULE_VIRTUAL + base.MODULE_BYTES + 4)):
                with self.assertRaises(ValueError):
                    pmgr.stage_adapter(data, {**symbols, name: value}, code)

    def test_sanitized_creation_lifetime_setup_deadlines_and_table_closure(self):
        native = ROOT / 'platform/native/ios6-10b500-pmgr'
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'frontend-test'
            subprocess.run(['clang', '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=undefined,address', '-fno-omit-frame-pointer',
                            '-I', native, ROOT / 'tests/ios6_pmgr_frontend_test.c',
                            native / 'frontend.c', '-o', output], check=True,
                           capture_output=True, text=True)
            result = subprocess.run([output], capture_output=True, text=True,
                                    env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_compiled_native_fits_and_contains_no_wait_or_privileged_mmio_setup(self):
        spec = importlib.util.spec_from_file_location(
            '_ios6_pmgr_test_builder', ROOT / 'scripts/run_ios6_10b500_pmgr_qemu.py')
        builder = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(builder)
        with tempfile.TemporaryDirectory(prefix='ios6-pmgr-test-', dir=ROOT / 'work') as tmp:
            code, symbols, receipt = builder.build(Path(tmp) / 'build')
            self.assertLessEqual(len(code), pmgr.CODE_BYTES)
            self.assertEqual(symbols['ios6_pmgr_entry'], pmgr.CODE_VIRTUAL)
            self.assertEqual(symbols['ctx'], pmgr.DATA_VIRTUAL)
            self.assertLessEqual(symbols['pmgr_data_end'], base.MODULE_VIRTUAL + base.MODULE_BYTES)
            self.assertFalse(receipt['physical_executed'])
            self.assertEqual(receipt['hardware_management_admitted'], [])
            text = subprocess.check_output(
                ['llvm-objdump', '-d', '--no-show-raw-insn', Path(tmp) / 'build/pmgr.elf'], text=True)
            self.assertNotRegex(text, r'\b(?:wfi|wfe|mcr|mrc|msr)\b')
            self.assertNotIn('xnu_io_map', symbols)
            for name in pmgr.NATIVE_FUNCTIONS:
                self.assertTrue(pmgr.CODE_VIRTUAL <= symbols[name] < pmgr.CODE_VIRTUAL + len(code))
            data, _, _ = self.fixture()
            with self.guards(data):
                pmgr.stage_adapter(data, symbols, code)


if __name__ == '__main__':
    unittest.main()
