"""Calendar encoding assertions for the A64 RTC synthetic QTest."""

from datetime import datetime, timezone
import importlib.util
from pathlib import Path
import unittest


script = Path(__file__).resolve().parents[1] / 'scripts/check_pinephone_rtc.py'
spec = importlib.util.spec_from_file_location('pinephone_rtc', script)
rtc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rtc)


class PinePhoneRTCTest(unittest.TestCase):
    def test_calendar_boundaries(self):
        self.assertEqual(rtc.calendar_words(datetime(1970, 1, 1, 0, 0, 0,
                                                      tzinfo=timezone.utc)),
                         (0x0101, 3 << 29))
        self.assertEqual(rtc.calendar_words(datetime(2024, 2, 29, 0, 0, 0,
                                                      tzinfo=timezone.utc))[0],
                         (1 << 22) | (54 << 16) | (2 << 8) | 29)
        self.assertEqual(rtc.calendar_words(datetime(2023, 12, 31, 23, 59, 59,
                                                      tzinfo=timezone.utc))[1],
                         (6 << 29) | (23 << 16) | (59 << 8) | 59)
        with self.assertRaises(ValueError):
            rtc.calendar_words(datetime(2034, 1, 1, tzinfo=timezone.utc))
