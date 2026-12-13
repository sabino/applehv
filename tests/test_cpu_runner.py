"""Original fixtures for CPU evidence validation; no emulator required here."""
import contextlib
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

SCRIPT = Path(__file__).resolve().parents[1] / 'scripts/run_cpu_tests.py'
SPEC = importlib.util.spec_from_file_location('cpu_runner', SCRIPT)
runner = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(runner)


class CpuEvidenceTests(unittest.TestCase):
    def normal(self):
        return '\n'.join([*(name + '=PASS' for name in runner.CHECKS), runner.HELLO, 'CPU_TEST_PASS',
                          'LEGACY_PPMR=UNDEFINED', 'PPMR_RESULT=0x0000000000000001',
                          'HCR_EL2=0x0000000000000000', 'UNEXPECTED_FAULT=0x0000000000000000',
                          'QEMU_TCG_ONLY; NO_APPLE_CODE; NO_PINEPHONE_EXECUTION'])

    def test_complete_report_and_truncation(self):
        self.assertTrue(runner.validate_output(self.normal()))
        self.assertFalse(runner.validate_output('CPU_TEST_PASS'))
        for check in runner.CHECKS:
            self.assertFalse(runner.validate_output(self.normal().replace(check + '=PASS', '')))

    def test_failure_cannot_be_hidden_by_pass_marker(self):
        for check in runner.CHECKS:
            self.assertFalse(runner.validate_output(self.normal().replace(check + '=PASS', check + '=FAIL')))
        self.assertFalse(runner.validate_output(self.normal() + '\nCPU_TEST_FAIL'))

    def test_conflicting_or_duplicate_fields_rejected(self):
        for extra in ('HCR_EL2=0x1', 'HCR_EL2=0x0000000000000000', 'CPU_TEST_PASS'):
            self.assertFalse(runner.validate_output(self.normal() + '\n' + extra))

    def test_changed_model_observation_requires_review(self):
        text = self.normal().replace('LEGACY_PPMR=UNDEFINED', 'LEGACY_PPMR=READ_COMPLETED')
        self.assertFalse(runner.validate_output(text))

    def test_uart_success_requires_guest_hello(self):
        self.assertFalse(runner.validate_output(self.normal().replace(runner.HELLO, '')))
        self.assertFalse(runner.validate_output(self.normal() + '\n' + runner.HELLO))

    def test_negative_control_requires_fault_evidence(self):
        text = ('NEGATIVE_CONTROL_PASS\nUNEXPECTED_FAULT=0x0000000000000001\n'
                'ESR_EL2=0x000000004a000054')
        self.assertTrue(runner.validate_output(text, negative=True))
        self.assertFalse(runner.validate_output(text))
        self.assertFalse(runner.validate_output('NEGATIVE_CONTROL_PASS', negative=True))
        self.assertFalse(runner.validate_output(text + '\nCPU_TEST_PASS', negative=True))

    def test_existing_evidence_is_not_overwritten(self):
        with tempfile.TemporaryDirectory() as temp:
            evidence = Path(temp) / 'report.json'
            evidence.write_text('preserve this evidence')
            with patch.object(runner.sys, 'argv', [str(SCRIPT), '--out', temp]), \
                 patch.object(runner.shutil, 'which', return_value='/synthetic/tool'), \
                 patch.object(runner, 'build') as build, \
                 contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit) as raised:
                    runner.main()
            self.assertEqual(raised.exception.code, 2)
            build.assert_not_called()
            self.assertEqual(evidence.read_text(), 'preserve this evidence')


if __name__ == '__main__':
    unittest.main()
