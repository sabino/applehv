"""Synthetic lifecycle contract and actual original A32 object checks."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

from scripts.run_a53_lifecycle_probe import PASS_LINES, validate_output

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / 'platform/native/pinephone-xnu-a53-lifecycle'


class A53LifecycleTest(unittest.TestCase):
    def test_probe_classification_requires_all_execution_evidence(self):
        complete = '\n'.join(PASS_LINES) + '\n'
        self.assertTrue(validate_output(complete))
        for line in PASS_LINES:
            self.assertFalse(validate_output(complete.replace(line + '\n', '')))
        self.assertFalse(validate_output(complete + 'A53_LIFECYCLE_FAIL\n'))
        self.assertFalse(validate_output(complete + PASS_LINES[0] + '\n'))
        negative = '\n'.join((*PASS_LINES[:2], 'A53_LIFECYCLE_FAIL')) + '\n'
        self.assertTrue(validate_output(negative, negative=True))
        self.assertFalse(validate_output(complete, negative=True))
        self.assertFalse(validate_output('A53_LIFECYCLE_FAIL\n', negative=True))

    def test_el2_receipt_uses_actual_privileged_readback_and_poc_publication(self):
        if not all(shutil.which(tool) for tool in ('clang', 'llvm-objdump')):
            self.skipTest('AArch64 LLVM tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            obj = Path(temporary) / 'receipt.o'
            subprocess.run(['clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                            '-c', str(NATIVE / 'el2_receipt.S'), '-o', str(obj)],
                           check=True, capture_output=True)
            dis = subprocess.check_output(['llvm-objdump', '-d', str(obj)], text=True)
        for register in ('CurrentEL', 'HCR_EL2', 'CPTR_EL2', 'HSTR_EL2'):
            self.assertIn(register, dis)
        for offset in ('0x20', '0x24', '0x28', '0x2c'):
            self.assertIn(f'[x0, #{offset}]', dis)
        self.assertIn('dc\tcvac, x0', dis)
        self.assertLess(dis.index('HSTR_EL2'), dis.index('dc\tcvac, x0'))
        self.assertGreaterEqual(dis.count('dsb\tsy'), 2)
        self.assertIn('isb', dis)

    def test_native_policy_and_reset_failure_ordering(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('Host C compiler unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / 'lifecycle'
            subprocess.run([compiler, '-std=c17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(NATIVE), str(NATIVE / 'lifecycle.c'),
                            str(ROOT / 'tests/a53_lifecycle_test.c'),
                            '-o', str(executable)], check=True, capture_output=True)
            result = subprocess.run([str(executable)], check=True, capture_output=True, text=True,
                                    timeout=5)
            self.assertIn('A53 lifecycle policy, absent port and drained reset: PASS', result.stdout)

    def test_original_a32_entries_link_without_firmware_addresses(self):
        if not all(shutil.which(tool) for tool in ('clang', 'ld.lld', 'llvm-objdump', 'llvm-nm')):
            self.skipTest('AArch32 LLVM tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary)
            objects = []
            for name in ('lifecycle.c', 'lifecycle_a32.S', 'reset_a32.S', 'reset_watchdog.c'):
                obj = out / (name + '.o')
                subprocess.run(['clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                                '-marm', '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9',
                                '-ffreestanding', '-fno-builtin', '-O2', '-Wall', '-Wextra',
                                '-Werror', '-c', str(NATIVE / name), '-o', str(obj)],
                               check=True, capture_output=True)
                objects.append(str(obj))
            elf = out / 'lifecycle.elf'
            subprocess.run(['ld.lld', '-e', 'ahv_a53_cold_prepare', '-o', str(elf), *objects],
                           check=True, capture_output=True)
            self.assertEqual(subprocess.check_output(['llvm-nm', '-u', str(elf)], text=True).strip(), '')
            dis = subprocess.check_output(['llvm-objdump', '-d', str(elf)], text=True)
            sample = re.search(r'<ahv_a53_read_entry_sample>:\n(.*?)(?=\n\n|\Z)', dis, re.S).group(1)
            self.assertEqual(len(re.findall(r'\bstr\b', sample)), 8)
            self.assertIn('#0x1c]', sample)
            self.assertNotRegex(dis, r'm[rc]+\s+p15, #0x0, \w+, c15, c2, #0x4')
            self.assertNotRegex(dis, r'\b(vldr|vstr|vmov|vpush|vpop|vldm|vstm|vadd|vsub)\b')
            reset = re.search(r'<ahv_a53_hvc_system_reset>:\n(.*?)(?=\n\n|\Z)', dis, re.S).group(1)
            self.assertIn('hvc\t#0x5253', reset)
            self.assertLess(reset.index('dsb\tsy'), reset.index('hvc\t#0x5253'))
            self.assertLess(reset.index('<ahv_a64_reset_watchdog_arm>'), reset.index('hvc\t#0x5253'))


if __name__ == '__main__':
    unittest.main()
