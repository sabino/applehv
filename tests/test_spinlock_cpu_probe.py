"""Strict classification of the original CPU probe, no Apple input."""
import unittest
from scripts.run_spinlock_cpu_probe import PASS_LINES, validate_output


class SpinlockCPUOutputTests(unittest.TestCase):
    def test_normal_requires_every_check_once_and_in_order(self):
        output = '\n'.join(PASS_LINES) + '\n'
        self.assertTrue(validate_output(output))
        for line in PASS_LINES:
            self.assertFalse(validate_output(output.replace(line + '\n', '')))
        self.assertFalse(validate_output(output + 'SPINLOCK_CPU_FAIL\n'))
        self.assertFalse(validate_output(output + PASS_LINES[0] + '\n'))

    def test_negative_control_cannot_report_success(self):
        self.assertTrue(validate_output('SPINLOCK_CPU_FAIL\n', negative=True))
        self.assertFalse(validate_output('SPINLOCK_CPU_FAIL\nSPINLOCK_CPU_FAIL\n', negative=True))
        self.assertFalse(validate_output('\n'.join(PASS_LINES), negative=True))
