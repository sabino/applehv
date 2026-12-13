"""Synthetic regression for a linked RTC entry shifted within its shim."""
import hashlib
import struct
import unittest

from scripts.check_pinephone_rtc_link import (GETTIME_LITERAL_VA, KERNEL_VA,
                                               RTC_LOAD_VA, check_binding,
                                               linked_symbols)


class CheckPinephoneRtcLinkTest(unittest.TestCase):
    def setUp(self):
        self.shim = bytes(range(64))
        self.kernel = bytearray(RTC_LOAD_VA - KERNEL_VA + len(self.shim))
        self.kernel[RTC_LOAD_VA - KERNEL_VA:] = self.shim
        self.symbols = {'diagnostic_calendar_entry': RTC_LOAD_VA,
                        'diagnostic_gettime_entry': RTC_LOAD_VA + 24}
        struct.pack_into('<I', self.kernel, GETTIME_LITERAL_VA - KERNEL_VA,
                         RTC_LOAD_VA + 25)

    def check(self):
        return check_binding(self.symbols, self.shim, self.kernel,
                             hashlib.sha256(self.kernel).hexdigest())

    def test_exact_linked_thumb_address_passes(self):
        self.assertEqual(self.check()['gettime_callsite'], hex(RTC_LOAD_VA + 25))

    def test_shifted_linked_entry_is_rejected(self):
        self.symbols['diagnostic_gettime_entry'] += 10
        with self.assertRaisesRegex(ValueError, 'does not match'):
            self.check()

    def test_wrong_pinned_kernel_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'SHA-256'):
            check_binding(self.symbols, self.shim, self.kernel, '0' * 64)

    def test_missing_shim_is_rejected(self):
        self.kernel[RTC_LOAD_VA - KERNEL_VA] ^= 1
        with self.assertRaisesRegex(ValueError, 'does not contain'):
            self.check()

    def test_nm_parser(self):
        self.assertEqual(linked_symbols('c0663800 T diagnostic_calendar_entry\n'
                                        'c0663824 T diagnostic_gettime_entry\n'
                                        '         U missing\n'),
                         {'diagnostic_calendar_entry': RTC_LOAD_VA,
                          'diagnostic_gettime_entry': RTC_LOAD_VA + 36})


if __name__ == '__main__':
    unittest.main()
