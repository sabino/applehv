"""Synthetic sector and UART controls for the native MMC write checker."""
from pathlib import Path
import tempfile
import unittest
from unittest import mock

from scripts import check_pinephone_xnu_write_evidence as evidence


SECTOR = 512
ZERO_FNV = evidence.fnv1a32(bytes(SECTOR))


def request(lba, count, direction):
    return (f'AppleHV MMC: request block={lba} count={count} '
            f'length={count * SECTOR} direction={direction}')


def read_request(lba, completion):
    return [request(lba, 1, 1),
            f'AppleHV MMC: sector={lba} status=c fnv={ZERO_FNV:x}',
            'AppleHV MMC: descriptor copied=512 offset=0',
            f'AppleHV MMC: completion={completion} status=0 bytes=512 high=0']


def write_request(lba, data, completion):
    return [request(lba, 1, 2),
            'AppleHV MMC: descriptor read=512 offset=0',
            f'AppleHV MMC: write sector={lba} status=c '
            f'fnv={evidence.fnv1a32(data):x}',
            f'AppleHV MMC: completion={completion} status=0 bytes=512 high=0']


class PinephoneXnuWriteEvidenceTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        self.before = root / 'before.img'
        self.after = root / 'after.img'
        self.uart = root / 'uart.txt'
        self.before.write_bytes(bytes(16 * SECTOR))
        self.after.write_bytes(bytes(16 * SECTOR))
        self.first = 4
        self.count = 8
        self.payload = bytes((i * 13 + 7) & 255 for i in range(SECTOR))

    def put_after(self, lba, data=None):
        with self.after.open('r+b') as card:
            card.seek(lba * SECTOR)
            card.write(self.payload if data is None else data)

    def run_case(self, lines):
        self.uart.write_text('\r'.join(lines) + '\r')
        return evidence.check(self.uart, self.before, self.after,
                              self.first, self.count)

    def test_interleaved_reads_write_and_trailing_read(self):
        self.put_after(5)
        lines = (read_request(0, 1) + write_request(5, self.payload, 2) +
                 read_request(7, 3) + [request(1, 1, 1)])
        result = self.run_case(lines)
        self.assertTrue(result['passed'], result)
        self.assertEqual(result['completed_writes'], 1)
        self.assertEqual(result['completed_reads'], 2)
        self.assertEqual(result['changed_sectors'], 1)
        self.assertEqual(result['last_completed_write_lba'], 5)
        self.assertTrue(result['trailing_incomplete_read_allowed'])
        self.assertTrue(result['before_preserved'])
        self.assertTrue(result['after_stable'])
        self.assertTrue(result['after_matches_last_write_fnv'])
        self.assertFalse(result['filesystem_mount_verified'])
        self.assertFalse(result['fresh_process_readback_verified'])
        self.assertFalse(result['power_loss_durability_verified'])

    def test_two_sector_write_offsets_and_completion_bytes(self):
        second = bytes((i * 17 + 3) & 255 for i in range(SECTOR))
        self.put_after(5)
        self.put_after(6, second)
        lines = [request(5, 2, 2),
                 'AppleHV MMC: descriptor read=512 offset=0',
                 f'AppleHV MMC: write sector=5 status=c '
                 f'fnv={evidence.fnv1a32(self.payload):x}',
                 'AppleHV MMC: descriptor read=512 offset=512',
                 f'AppleHV MMC: write sector=6 status=c '
                 f'fnv={evidence.fnv1a32(second):x}',
                 'AppleHV MMC: completion=1 status=0 bytes=1024 high=0']
        result = self.run_case(lines)
        self.assertTrue(result['passed'], result)
        self.assertEqual(result['completed_write_sectors'], 2)
        self.assertEqual(result['changed_sectors'], 2)

    def test_last_successful_write_wins(self):
        first_payload = bytes([0x33]) * SECTOR
        self.put_after(5)
        result = self.run_case(write_request(5, first_payload, 1) +
                               write_request(5, self.payload, 2))
        self.assertTrue(result['passed'], result)
        self.assertEqual(result['completed_writes'], 2)
        self.assertEqual(result['last_written_lbas'], 1)

    def test_logged_fnv_must_match_final_after_sector(self):
        self.put_after(5)
        bad = write_request(5, bytes([1]) * SECTOR, 1)
        result = self.run_case(bad)
        self.assertFalse(result['passed'])
        self.assertIn('after-card FNV mismatch', ' '.join(result['errors']))

    def test_changed_sector_must_be_logged_and_in_range(self):
        self.put_after(5)
        self.put_after(14)
        result = self.run_case(write_request(6, bytes(SECTOR), 1))
        self.assertFalse(result['passed'])
        self.assertFalse(result['changes_within_writable_range'])
        self.assertFalse(result['changed_sectors_have_completed_writes'])
        self.assertIn('outside writable range', ' '.join(result['errors']))

    def test_write_outside_declared_range_is_rejected(self):
        self.put_after(3)
        result = self.run_case(write_request(3, self.payload, 1))
        self.assertFalse(result['passed'])
        self.assertIn('write request outside writable range',
                      ' '.join(result['errors']))

    def test_missing_duplicate_and_wrong_write_completion(self):
        self.put_after(5)
        complete = write_request(5, self.payload, 1)
        missing = self.run_case(complete[:-1])
        self.assertFalse(missing['passed'])
        self.assertIn('trailing incomplete write', ' '.join(missing['errors']))
        duplicate = self.run_case(complete + complete[-1:])
        self.assertFalse(duplicate['passed'])
        self.assertIn('without pending request', ' '.join(duplicate['errors']))
        wrong = complete.copy()
        wrong[-1] = wrong[-1].replace('completion=1', 'completion=2')
        result = self.run_case(wrong)
        self.assertFalse(result['passed'])
        self.assertIn('completion ID', ' '.join(result['errors']))
        wrong = complete.copy()
        wrong[-1] = wrong[-1].replace('bytes=512', 'bytes=0')
        result = self.run_case(wrong)
        self.assertFalse(result['passed'])
        self.assertIn('completion result mismatch', ' '.join(result['errors']))

    def test_missing_or_duplicate_write_event_is_rejected(self):
        self.put_after(5)
        complete = write_request(5, self.payload, 1)
        for lines in (complete[:1] + complete[2:],
                      complete[:2] + complete[3:],
                      complete[:3] + complete[2:]):
            with self.subTest(lines=lines):
                result = self.run_case(lines)
                self.assertFalse(result['passed'])
                self.assertTrue(any('mismatch' in error or
                                    'before full transfer' in error
                                    for error in result['errors']))

    def test_wrong_lba_copy_and_status_are_rejected(self):
        self.put_after(5)
        complete = write_request(5, self.payload, 1)
        wrong = complete.copy()
        wrong[1] = wrong[1].replace('read=512', 'read=511')
        self.assertIn('descriptor transfer mismatch',
                      ' '.join(self.run_case(wrong)['errors']))
        wrong = complete.copy()
        wrong[2] = wrong[2].replace('sector=5', 'sector=6')
        self.assertIn('sector LBA', ' '.join(self.run_case(wrong)['errors']))
        wrong = complete.copy()
        wrong[2] = wrong[2].replace('status=c', 'status=0')
        self.assertIn('sector LBA, status',
                      ' '.join(self.run_case(wrong)['errors']))

    def test_unknown_direction_rejected_request_and_panic(self):
        self.put_after(5)
        lines = write_request(5, self.payload, 1) + [
            request(6, 1, 3),
            'AppleHV MMC: request rejected transfer-result=4',
            'panic(cpu 0 caller 0x1234): synthetic',
        ]
        result = self.run_case(lines)
        self.assertFalse(result['passed'])
        self.assertIn('invalid request shape, range or direction',
                      ' '.join(result['errors']))
        self.assertIn('request rejected', ' '.join(result['errors']))
        self.assertIn('panic marker', ' '.join(result['errors']))

    def test_explicit_nub_failure_markers_are_rejected(self):
        self.put_after(5)
        complete = write_request(5, self.payload, 1)
        failures = (
            'AppleHV MMC: queue full block=6 count=1',
            'AppleHV MMC: request failed transfer-result=4',
            'AppleHV MMC: invalid transfer completion count=0',
        )
        for marker in failures:
            with self.subTest(marker=marker):
                result = self.run_case(complete + [marker])
                self.assertFalse(result['passed'])
                prefix = marker.split(' block=')[0].split('=')[0]
                self.assertIn(f'MMC failure marker: {prefix}',
                              ' '.join(result['errors']))

    def test_truncated_final_read_marker_remains_failure(self):
        self.put_after(5)
        lines = write_request(5, self.payload, 1) + [
            request(6, 1, 1),
            f'AppleHV MMC: sector=6 status=c fnv={ZERO_FNV:x}',
            'AppleHV MMC: descriptor copied=512 offs',
        ]
        result = self.run_case(lines)
        self.assertFalse(result['passed'])
        self.assertTrue(result['trailing_incomplete_read_allowed'])
        self.assertIn('malformed transfer marker', ' '.join(result['errors']))

    def test_no_write_or_no_change_cannot_pass(self):
        self.assertIn('no completed writes',
                      ' '.join(self.run_case(read_request(0, 1))['errors']))
        result = self.run_case(write_request(5, bytes(SECTOR), 1))
        self.assertFalse(result['passed'])
        self.assertIn('no changed sectors', ' '.join(result['errors']))

    def test_before_mutation_during_check_is_detected(self):
        self.put_after(5)
        original = evidence._parse_uart

        def mutate(*args):
            with self.before.open('r+b') as card:
                card.seek(2 * SECTOR)
                card.write(bytes([0x42]) * SECTOR)
            return original(*args)

        with mock.patch.object(evidence, '_parse_uart', side_effect=mutate):
            result = self.run_case(write_request(5, self.payload, 1))
        self.assertFalse(result['passed'])
        self.assertFalse(result['before_preserved'])

    def test_input_bounds_and_regular_file(self):
        self.uart.write_bytes(b'x' * (evidence.MAX_UART_BYTES + 1))
        with self.assertRaisesRegex(ValueError, 'UART exceeds size bound'):
            evidence.check(self.uart, self.before, self.after, 4, 8)
        self.uart.write_text('')
        self.after.write_bytes(bytes(15 * SECTOR))
        with self.assertRaisesRegex(ValueError, 'equal nonzero'):
            evidence.check(self.uart, self.before, self.after, 4, 8)
        self.after.write_bytes(bytes(16 * SECTOR))
        with self.assertRaisesRegex(ValueError, 'writable range exceeds'):
            evidence.check(self.uart, self.before, self.after, 14, 4)
        link = self.after.parent / 'link.img'
        link.symlink_to(self.after)
        with self.assertRaises(OSError):
            evidence.check(self.uart, self.before, link, 4, 8)


if __name__ == '__main__':
    unittest.main()
