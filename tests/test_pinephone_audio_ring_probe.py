"""Reject incomplete execution evidence and incorrect captured audio bytes."""
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from run_pinephone_audio_ring_probe import samples_valid, serial_valid


class AudioRingEvidenceTests(unittest.TestCase):
    def test_checks_samples_order_guards_and_length(self):
        expected = bytes(range(13, 17)) + bytes(range(1, 9)) + b'\xa5' * 4
        self.assertTrue(samples_valid(expected))
        for index in range(len(expected)):
            damaged = bytearray(expected)
            damaged[index] ^= 1
            self.assertFalse(samples_valid(bytes(damaged)))
        self.assertFalse(samples_valid(expected[:-1]))
        self.assertFalse(samples_valid(expected + b'\0'))

    def test_requires_complete_ordered_unique_guest_result(self):
        begin = 'NATIVE_AUDIO_RING_A32_BEGIN\n'
        end = 'NATIVE_AUDIO_RING_A32_PASS\n'
        self.assertTrue(serial_valid(begin + end))
        for invalid in (begin, end, end + begin, begin + begin + end,
                        begin + end + end, begin + 'FAIL\n' + end,
                        begin + 'NATIVE_AUDIO_RING_FAULT\n' + end):
            self.assertFalse(serial_valid(invalid))
