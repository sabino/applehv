"""Original bounded SWP backend checks; no firmware or physical execution."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from scripts.run_swp_backend_probe import (COMMON_LINES, FINAL_LINES, NORMAL_LINES,
    REGISTERS, validate_exclusive_disassembly, validate_output)

ROOT = Path(__file__).resolve().parents[1]
COMPAT = ROOT / 'platform/native/pinephone-xnu-compat'
LIFECYCLE = ROOT / 'platform/native/pinephone-xnu-a53-lifecycle'


class SwpBackendTests(unittest.TestCase):
    def test_backend_and_bridge_contract(self):
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / 'swp-backend'
            sources = [COMPAT / name for name in (
                'swp_backend.c', 'swp_platform_a53.c', 'swp_bridge.c',
                'swp_emulate.c', 'undef_probe.c')]
            subprocess.run(['cc', '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-I', str(COMPAT),
                            *map(str, sources), str(LIFECYCLE / 'lifecycle.c'),
                            str(ROOT / 'tests/swp_backend_test.c'),
                            '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True, env=os.environ.copy())

    def test_cpu_receipt_rejects_missing_duplicate_and_misleading_markers(self):
        registers = ''.join(f'{name}={value:08x}\n' for name, value in REGISTERS.items())
        normal = registers + '\n'.join(COMMON_LINES + NORMAL_LINES + FINAL_LINES) + '\n'
        self.assertTrue(validate_output(normal, 'normal'))
        for bad in (normal.replace('SYNTHETIC_SWP_TRAP_AND_PAR_ATTRIBUTES\n', ''),
                    normal + 'MIDR=410fd034\n', normal + 'SWP_BACKEND_FAIL\n',
                    normal.replace('PAR_RW=40500200', 'PAR_RW=405002fc')):
            self.assertFalse(validate_output(bad, 'normal'))
        negative = registers + '\n'.join(COMMON_LINES +
                       ('SWP_BACKEND_FAIL=UNEXPECTED_UNDEF_FALLBACK',)) + '\n'
        self.assertTrue(validate_output(negative, 'unexpected-undefined'))
        self.assertFalse(validate_output(negative, 'normal'))

    def test_actual_production_and_retry_exclusive_instruction_pairs(self):
        compiler, objdump = shutil.which('clang'), shutil.which('llvm-objdump')
        if not compiler or not objdump:
            self.skipTest('Clang and LLVM objdump are required for A32 inspection')
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary)
            for forced in (False, True):
                obj = path / f'atomic-{forced}.o'
                flags = ['-DAHV_SWP_PROBE_FORCE_RETRY=1'] if forced else []
                subprocess.run([compiler, '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                                '-marm', *flags, '-c', str(COMPAT / 'swp_backend_a32.S'),
                                '-o', str(obj)], check=True, capture_output=True)
                disassembly = subprocess.run([objdump, '-d', str(obj)], check=True,
                                             capture_output=True, text=True).stdout
                self.assertTrue(validate_exclusive_disassembly(disassembly, forced))
                self.assertFalse(validate_exclusive_disassembly(disassembly, not forced))
                self.assertFalse(validate_exclusive_disassembly(
                    disassembly.replace('strexb', 'strb'), forced))


if __name__ == '__main__':
    unittest.main()
