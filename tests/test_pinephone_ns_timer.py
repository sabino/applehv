"""Synthetic journal controls for the security-enabled timer probe."""
import struct
import unittest
from scripts.run_pinephone_ns_timer import validate_journal


def journal(*, missing=False, irq=30, ticks=3, elapsed=18000000, ctl=2):
    groups = [(90, [0x1d3, 0, 24000000, 2, 2]),
              (91, [0x408, 0, 0, 0, 0]),
              (92, [1, 1, 0 if missing else 1 << 30, 255, 128])]
    if not missing:
        groups += [(93, [irq, count]) for count in (1, 2, 3)]
    groups += [(97, [ticks, 0, elapsed, 0, ctl, 2]), (95 if missing else 94, [])]
    events = []
    for stage, words in groups:
        events.append((1, stage))
        for value in words:
            events += [(3, value & 65535), (3, value >> 16)]
    data = bytearray(4096)
    struct.pack_into('<8I', data, 0, 0x31564841, 1, 508, len(events), 0,
                     groups[-1][0], 0, 32)
    for seq, (kind, value) in enumerate(events):
        struct.pack_into('<2I', data, 32 + seq * 8, kind << 24 | value, seq + 1)
    return data


class NsTimerTests(unittest.TestCase):
    def test_expected_frequency_required_when_requested(self):
        self.assertTrue(validate_journal(journal(), expected_hz=24000000))
        self.assertFalse(validate_journal(journal(), expected_hz=62500000))

    def test_real_irq_sequence_required(self):
        self.assertTrue(validate_journal(journal()))
        for kwargs in ({'irq':27}, {'ticks':2}, {'elapsed':100}, {'ctl':1}):
            self.assertFalse(validate_journal(journal(**kwargs)))

    def test_missing_group_must_time_out(self):
        self.assertTrue(validate_journal(journal(missing=True, ticks=0,
                                               elapsed=48000001), True))
        self.assertFalse(validate_journal(journal(missing=True, ticks=0), True))
        self.assertFalse(validate_journal(journal(), True))

    def test_explicit_physical_prefix(self):
        data = journal()
        count = struct.unpack_from('<I', data, 12)[0]
        # One original initializer stage before the probe starts.
        data[40:40+count*8] = data[32:32+count*8]
        struct.pack_into('<2I', data, 32, 1 << 24 | 96, 1)
        for index in range(count):
            struct.pack_into('<I', data, 44+index*8, index+2)
        struct.pack_into('<I', data, 12, count+1)
        self.assertFalse(validate_journal(data))
        self.assertTrue(validate_journal(data, physical_prefix=True))

    def test_torn_record_rejected(self):
        data = journal()
        struct.pack_into('<I', data, 36, 0)
        self.assertFalse(validate_journal(data))


if __name__ == '__main__':
    unittest.main()
