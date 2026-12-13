"""AXP803 register readback and transaction-error guest controls."""

from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import check_qemu_pinephone_axp803 as probe  # noqa: E402


class QemuPinephoneAxp803Test(unittest.TestCase):
    def test_sequence_and_capture_validation(self):
        self.assertEqual(probe.OPERATIONS[0], ('read', 3, None, 1, 0x51))
        self.assertIn(('write', 0x12, 0x18, 1, None), probe.OPERATIONS)
        self.assertIn(('write', 0x15, 0x1f, 2, None), probe.OPERATIONS)
        self.assertEqual(probe.EXPECTED[-1], probe.MARKER)
        response = ''.join(f'0x{word:08x} ' for word in probe.EXPECTED)
        self.assertEqual(probe.parse_words(response, len(probe.EXPECTED)),
                         probe.EXPECTED)
        with self.assertRaises(ValueError):
            probe.parse_words(response[:-12], len(probe.EXPECTED))

    def test_output_must_be_new(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'existing'
            output.mkdir()
            fixture = ROOT / 'scripts/check_qemu_pinephone_axp803.py'
            with self.assertRaises(FileExistsError):
                probe.run(fixture, fixture, output)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_guest_both_security_views(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = probe.run(
                ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                Path(temporary) / 'probe')
            self.assertTrue(result['passed'], result)
            self.assertEqual(len(result['modes']), 2)
            self.assertTrue(all(mode['negative_logged'] for mode in result['modes']))

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/'
         'qemu-system-aarch64').exists() and
        (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_opt_in_cdp_current_limit_and_noncharging_status(self):
        operations = (
            ('read', 0x03, None, 1, 0x51),
            ('read', 0x00, None, 1, 0x20),
            ('read', 0x01, None, 1, 0x30),
            ('read', 0x2f, None, 1, 0x40),
            ('read', 0x35, None, 1, 0x18),
            ('write', 0x35, 0x38, 1, None),
            ('read', 0x35, None, 1, 0x38),
            ('write', 0x35, 0x28, 1, None),
            ('read', 0x35, None, 1, 0x28),
            ('write', 0x35, 0x48, 2, None),
            ('read', 0x35, None, 1, 0x28),
        )
        expected = tuple(word for _, _, _, status, data in operations
                         for word in ((status, data) if data is not None
                                      else (status,))) + (probe.MARKER,)
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            reset, guest = base / 'reset.bin', base / 'guest.bin'
            probe.compile_binary(probe.RESET_SOURCE, 0, reset,
                                 'clang', 'llvm-objcopy')
            probe.compile_binary(probe.probe_source(operations), 0x40080000,
                                 guest, 'clang', 'llvm-objcopy')
            for secure in (False, True):
                result = probe.run_one(
                    ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                    ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                    reset, guest, base / str(secure), secure,
                    expected=expected, machine_extra=',pmic-test-cdp=on',
                    negative_patterns=('unsupported AXP803 write reg 0x35 data 0x48',))
                self.assertTrue(result['passed'], result)

    @unittest.skipUnless(
        (ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64').exists()
        and (ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb').exists(),
        'QEMU build or reviewed test DTB unavailable')
    def test_explicit_read_only_battery_fixtures(self):
        fixtures = {
            1: {0:0x3c, 1:0x70, 0xb9:0xa5, 0x7a:6, 0x7b:4, 0x7c:0, 0x7d:0},
            2: {0:8, 1:0x30, 0xb9:0xa4, 0x7a:0, 0x7b:0, 0x7c:12, 0x7d:8},
            3: {0:8, 1:0x30, 0xb9:0x82, 0x7a:0, 0x7b:0, 0x7c:12, 0x7d:8},
            4: {0:8, 1:0x30, 0xb9:37, 0x7a:0, 0x7b:0, 0x7c:12, 0x7d:8},
            5: {0:0x38, 1:0x70, 0xb9:0xe4, 0x7a:0, 0x7b:0, 0x7c:0, 0x7d:0},
        }
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            reset = base / 'reset.bin'
            probe.compile_binary(probe.RESET_SOURCE, 0, reset, 'clang', 'llvm-objcopy')
            for state, registers in fixtures.items():
                registers.update({0x82:0xc0, 0x30:1, 0x35:0x18, 0x78:0xd6, 0x79:8})
                operations = tuple(('read', reg, None, 1, value)
                                   for reg, value in registers.items()) + (
                    ('write', 0xb9, 0xff, 2, None),
                    ('read', 0xb9, None, 1, registers[0xb9]),
                    ('read', 0x99, None, 2, None))
                expected = tuple(word for _, _, _, status, data in operations
                                 for word in ((status, data) if data is not None else (status,))) + (probe.MARKER,)
                guest = base / f'guest-{state}.bin'
                probe.compile_binary(probe.probe_source(operations), 0x40080000,
                                     guest, 'clang', 'llvm-objcopy')
                for secure in (False, True):
                    result = probe.run_one(
                        ROOT / 'vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64',
                        ROOT / 'work/a32-ns-timer-qemu-002/valid/128.dtb',
                        reset, guest, base / f'{state}-{secure}', secure,
                        expected=expected, machine_extra=f',battery-test-state={state}',
                        negative_patterns=('unsupported AXP803 write reg 0xb9',
                                           'unsupported AXP803 read reg 0x99'))
                    self.assertTrue(result['passed'], result)


if __name__ == '__main__':
    unittest.main()
