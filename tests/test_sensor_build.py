"""Compile original native glue from synthetic guards without Apple inputs."""
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest

from applehv.sensor_bindings import emit_sensor_header
from applehv.sensor_build import (SOURCE, SOURCES, DIAGNOSTIC_SOURCES,
                                  _reader, build_sensor_candidate)
from tests import test_sensor_bindings as binding_fixtures


class SensorBuildTests(unittest.TestCase):
    def test_original_identity_rejection_creates_no_candidate(self):
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-build-') as directory:
            root = Path(directory)
            kernel = root / 'kernel'; kernel.write_bytes(b'original synthetic counterfeit')
            with self.assertRaises(ValueError):
                build_sensor_candidate(kernel, root / 'output')
            self.assertFalse((root / 'output').exists())

    def test_macho_reader_bounds_and_no_zero_fill_guess(self):
        header = struct.pack('<7I', 0xfeedface, 12, 6, 2, 1, 56, 0)
        segment = struct.pack('<II16s8I', 1, 56, b'__TEXT', 0xc0000000,
                              8, 84, 4, 7, 5, 0, 0)
        read = _reader(header + segment + b'test')
        self.assertEqual(read(0xc0000000, 4), b'test')
        for address, length in ((0xc0000000, 5), (0xc0000004, 1), (0xbfffffff, 1)):
            with self.assertRaises(ValueError):
                read(address, length)
        for blob in (b'bad', header + segment[:-1],
                     header + segment[:4] + struct.pack('<I', 4) + segment[8:] + b'test'):
            with self.assertRaises(ValueError):
                _reader(blob)

    def _cross_build(self, sources, exports):
        clang, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(clang and linker and nm, 'Native cross-build tools are required')
        profile, _, read = binding_fixtures.SensorBindingTests().synthetic_fixture()
        with tempfile.TemporaryDirectory(prefix='applehv-native-sensor-') as directory:
            output = Path(directory)
            (output / 'sensor_abi.h').write_text(emit_sensor_header(profile, read))
            objects = []
            for name in sources:
                target = output / (name + '.o')
                subprocess.run([clang, '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                                '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                                '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                                '-fno-pic', '-Os', '-Wall', '-Wextra', '-Werror',
                                '-I', str(SOURCE), '-I', str(output), '-c',
                                str(SOURCE / name), '-o', str(target)],
                               check=True, capture_output=True, text=True)
                objects.append(str(target))
            module = output / 'sensors.o'
            subprocess.run([linker, '-r', *objects, '-o', str(module)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([nm, '--undefined-only', str(module)],
                                    check=True, capture_output=True, text=True)
            self.assertEqual(result.stdout.strip(), '')
            symbols = subprocess.run([nm, '--defined-only', str(module)],
                                     check=True, capture_output=True, text=True).stdout
            for name in exports:
                self.assertIn(' T ' + name, symbols)
            return symbols

    def test_original_native_module_is_freestanding_and_unpublished(self):
        self._cross_build(SOURCES, tuple('ahv_sensor_' + name for name in
                          ('prepare', 'publish', 'shutdown', 'dispose')))

    def test_diagnostic_has_no_stock_provider_or_kext_lifecycle_exports(self):
        symbols = self._cross_build(DIAGNOSTIC_SOURCES, tuple('ahv_sensor_diag_' + name
            for name in ('open', 'probe', 'sample', 'report', 'cleanup')))
        self.assertNotIn(' T ahv_sensor_prepare', symbols)
        self.assertNotIn(' T ahv_sensor_publish', symbols)

    def test_unknown_candidate_component_creates_nothing(self):
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-component-') as directory:
            output = Path(directory) / 'output'
            with self.assertRaises(ValueError):
                build_sensor_candidate('does-not-exist', output, component='unknown')
            self.assertFalse(output.exists())
