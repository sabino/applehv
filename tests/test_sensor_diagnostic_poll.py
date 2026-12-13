"""Original raw-MPU poll fixtures; no device, UART or firmware inputs."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-sensors'


class SensorDiagnosticPollTests(unittest.TestCase):
    def test_cadence_retry_foreign_owner_faults_and_cleanup(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-poll-') as directory:
            target = Path(directory) / 'test'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            '-I', str(SOURCE), str(ROOT / 'tests/sensor_diagnostic_poll_test.c'),
                            str(SOURCE / 'diagnostic_poll.c'), '-o', str(target)],
                           check=True, capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True, capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_DIAGNOSTIC_POLL_PASS')

    def test_real_original_diagnostic_transport_and_restore_in_synthetic_mmio(self):
        compiler = shutil.which('cc')
        self.assertIsNotNone(compiler)
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-poll-integration-') as directory:
            target = Path(directory) / 'test'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Wpedantic',
                            '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                            '-I', str(SOURCE),
                            str(ROOT / 'tests/sensor_diagnostic_poll_integration_test.c'),
                            *(str(SOURCE / name) for name in
                              ('diagnostic_poll.c', 'mpu_diagnostic.c', 'a64_twi1.c', 'mpu6050.c')),
                            '-o', str(target)], check=True, capture_output=True, text=True)
            result = subprocess.run([str(target)], check=True, capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.stdout.strip(), 'SYNTHETIC_DIAGNOSTIC_POLL_INTEGRATION_PASS')

    def test_poll_helper_is_freestanding_with_original_memory_helpers(self):
        clang, linker, nm = map(shutil.which, ('clang', 'ld.lld', 'llvm-nm'))
        self.assertTrue(clang and linker and nm)
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-poll-arm-') as directory:
            layout = Path(directory) / 'layout.c'
            layout.write_text('#include "diagnostic_poll.h"\n#include <stddef.h>\n'
                              '_Static_assert(sizeof(AhvDiagnosticPoll)==72,"private ARM state");\n'
                              '_Static_assert(offsetof(AhvDiagnosticPoll,last_attempt_ticks)==32,"counter");\n'
                              '_Static_assert(offsetof(AhvDiagnosticPoll,owns)==65,"ownership");\n')
            subprocess.run([clang, '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                            '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffreestanding',
                            '-I', str(SOURCE), '-fsyntax-only', str(layout)],
                           check=True, capture_output=True, text=True)
            objects = []
            for name in ('diagnostic_poll.c', 'sensor_mem.c'):
                target = Path(directory) / (name + '.o')
                subprocess.run([clang, '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                                '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                                '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
                                '-fno-pic', '-fno-unwind-tables', '-Os',
                                '-Wall', '-Wextra', '-Werror', '-I', str(SOURCE),
                                '-c', str(SOURCE / name), '-o', str(target)],
                               check=True, capture_output=True, text=True)
                objects.append(str(target))
            module = Path(directory) / 'poll.o'
            subprocess.run([linker, '-r', *objects, '-o', str(module)],
                           check=True, capture_output=True, text=True)
            undefined = subprocess.run([nm, '--undefined-only', str(module)],
                                       check=True, capture_output=True, text=True)
            self.assertEqual(undefined.stdout.strip(), '')
            symbols = subprocess.run([nm, '--defined-only', str(module)],
                                     check=True, capture_output=True, text=True).stdout
            for name in ('start', 'tick', 'stop'):
                self.assertIn(' T ahv_diag_poll_' + name, symbols)
            self.assertNotIn(' T ahv_sensor_publish', symbols)
