"""Synthetic control flow for one-page DRAM diagnostics; no hardware access."""
import hashlib
import importlib.util
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location('dram', Path(__file__).resolve().parents[1] /
                                             'scripts/run_pinephone_fel_dram.py')
dram = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(dram)


class DramTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        data = bytearray(128)
        data[4:12] = b'eGON.BT0'
        data[20:24] = b'SPL\x02'
        struct.pack_into('<II', data, 12, 0x5F0A6C39, len(data))
        struct.pack_into('<I', data, 12, sum(struct.unpack('<32I', data)) & 0xFFFFFFFF)
        self.spl = self.root / 'spl.bin'
        self.spl.write_bytes(data)
        self.digest = hashlib.sha256(data).hexdigest()
        self.original = bytes((i * 7) & 255 for i in range(dram.TEST_SIZE))
        self.memory = self.original
        self.calls = []
        self.mib = 3072
        self.corrupt = False
        self.failed_write = False
        self.timeout_on = None
        self.internal_error_on = None
        self.internal_error = 'usb_bulk_recv() ERROR -7: Operation timed out'
        self.timeouts = []
        self.timeout_partial_bytes = 2048

    def fake(self, command, **kwargs):
        operation = command[3]
        self.calls.append(command[3:])
        target = Path(command[-1]) if operation in ('read', 'write') else None
        if self.timeout_on == (operation, target.name if target else None):
            self.timeouts.append(kwargs.get('timeout'))
            # A timed-out transport can leave a write partly applied. Model that
            # uncertainty before raising so tests catch blind restore attempts.
            if operation == 'write':
                data = target.read_bytes()
                self.memory = data[:self.timeout_partial_bytes] + self.memory[self.timeout_partial_bytes:]
            raise subprocess.TimeoutExpired(command, kwargs.get('timeout'))
        if self.internal_error_on == (operation, target.name if target else None):
            return subprocess.CompletedProcess(command, 2, '', self.internal_error)
        if operation == 'read':
            if command[4] == '0x10000':
                header = bytearray(96)
                header[4:12] = b'eGON.FEL'
                header[20:24] = b'SPL\x03'
                struct.pack_into('<I', header, 36, self.mib)
                target.write_bytes(header)
            else:
                target.write_bytes(self.memory)
        elif operation == 'write':
            source = target
            prior_memory = self.memory
            source_data = source.read_bytes()
            self.memory = source_data
            if source.name.startswith('pattern'):
                if self.corrupt:
                    self.memory = b'X' + self.memory[1:]
                if self.failed_write:
                    self.memory = (source_data[:self.timeout_partial_bytes] +
                                   prior_memory[self.timeout_partial_bytes:])
                    return subprocess.CompletedProcess(command, 1, '', 'partial transfer')
        return subprocess.CompletedProcess(command, 0, 'AWUSBFEX soc=00001689(A64) ok\n', '')

    def run_case(self):
        return dram.run_probe('/fake/fel', '003:009', self.spl, self.digest,
                              self.root / 'run', self.fake)

    def test_success_restores_original_page(self):
        report = self.run_case()
        self.assertTrue(report['passed'])
        self.assertTrue(report['restored'])
        self.assertEqual(report['patterns_matched'], 2)
        self.assertEqual(self.memory, self.original)
        self.assertEqual(self.calls[-1], ['version'])
        self.assertFalse(report['storage_write_requested'])

    def test_pattern_failure_restores_page(self):
        self.corrupt = True
        report = self.run_case()
        self.assertFalse(report['passed'])
        self.assertTrue(report['restored'])
        self.assertEqual(self.memory, self.original)

    def test_partial_write_error_marks_unknown_and_skips_restore(self):
        self.failed_write = True
        report = self.run_case()
        self.assertFalse(report['passed'])
        self.assertFalse(report['restored'])
        self.assertEqual(report['device_state'], 'unknown')
        self.assertIn('restoration_skipped', report)
        self.assertNotEqual(self.memory, self.original)
        self.assertEqual(self.calls[-1][0], 'write')
        self.assertEqual(Path(self.calls[-1][-1]).name, 'pattern-0.bin')
        self.assertEqual(sum(call[0] == 'write' for call in self.calls), 1)

    def test_sunxi_fel_internal_timeout_error_skips_restore(self):
        self.internal_error_on = ('read', 'readback-0.bin')
        report = self.run_case()
        self.assertFalse(report['passed'])
        self.assertEqual(report['device_state'], 'unknown')
        self.assertIn('restoration_skipped', report)
        self.assertFalse(report['restored'])
        self.assertEqual(self.calls[-1][0], 'read')
        self.assertEqual(Path(self.calls[-1][-1]).name, 'readback-0.bin')
        self.assertEqual(sum(call[0] == 'write' for call in self.calls), 1)
        failed = report['commands'][-1]
        self.assertEqual(failed['returncode'], 2)
        self.assertIn(self.internal_error, failed['stderr'])
        self.assertEqual(failed['device_state'], 'unknown')

    def test_pattern_write_timeout_does_not_issue_blind_restore(self):
        self.timeout_on = ('write', 'pattern-0.bin')
        report = self.run_case()
        self.assertFalse(report['passed'])
        self.assertEqual(report['device_state'], 'unknown')
        self.assertIn('restoration_skipped', report)
        self.assertFalse(report['restored'])
        pattern = (self.root / 'run/pattern-0.bin').read_bytes()
        self.assertEqual(self.memory[:self.timeout_partial_bytes], pattern[:self.timeout_partial_bytes])
        self.assertNotEqual(self.memory, self.original)
        self.assertEqual(self.calls[-1][0], 'write')
        self.assertEqual(Path(self.calls[-1][-1]).name, 'pattern-0.bin')
        self.assertEqual(sum(call[0] == 'write' for call in self.calls), 1)
        self.assertEqual(self.timeouts, [30])

    def test_readback_timeout_does_not_issue_restore_write(self):
        self.timeout_on = ('read', 'readback-0.bin')
        report = self.run_case()
        self.assertFalse(report['passed'])
        self.assertEqual(report['device_state'], 'unknown')
        self.assertIn('restoration_skipped', report)
        self.assertFalse(report['restored'])
        self.assertEqual(self.calls[-1][0], 'read')
        self.assertEqual(Path(self.calls[-1][-1]).name, 'readback-0.bin')
        self.assertEqual(sum(call[0] == 'write' for call in self.calls), 1)
        self.assertEqual(self.timeouts, [30])

    def test_restore_write_timeout_stops_followup_transport_calls(self):
        self.corrupt = True
        self.timeout_on = ('write', 'original.bin')
        report = self.run_case()
        self.assertFalse(report['passed'])
        self.assertEqual(report['device_state'], 'unknown')
        self.assertIn('restore_error', report)
        self.assertEqual(self.calls[-1][0], 'write')
        self.assertEqual(Path(self.calls[-1][-1]).name, 'original.bin')
        self.assertEqual(self.timeouts, [30])

    def test_wrong_memory_size_prevents_dram_access(self):
        self.mib = 2048
        report = self.run_case()
        self.assertFalse(report['passed'])
        self.assertFalse(any(call[0] == 'write' for call in self.calls))
        self.assertFalse(any(hex(dram.TEST_ADDRESS) in call for call in self.calls))

    def test_invalid_spl_prevents_device_calls(self):
        for data in (b'bad', self.spl.read_bytes() + b'extra'):
            self.spl.write_bytes(data)
            self.digest = hashlib.sha256(data).hexdigest()
            with self.assertRaises(ValueError):
                self.run_case()
        self.assertEqual(self.calls, [])

    def test_checksum_and_return_header_checks(self):
        data = bytearray(self.spl.read_bytes())
        data[-1] ^= 1
        with self.assertRaises(ValueError):
            dram.validate_spl(data, hashlib.sha256(data).hexdigest())
        with self.assertRaises(ValueError):
            dram.trained_size(bytes(96))


if __name__ == '__main__':
    unittest.main()
