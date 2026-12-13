"""Synthetic 32-bit physical-memory layout safety checks."""

import unittest

from applehv.memory_layout import MemoryRange, validate_memory_layout


P = 4096


class MemoryLayoutTest(unittest.TestCase):
    def test_valid_adjacent_reservations_and_last_u32_page(self):
        backed = (MemoryRange('ram-low', 0x10000000, 8 * P),
                  MemoryRange('ram-high', 0xffffe000, 2 * P))
        reservations = (MemoryRange('allocator', 0x10000000, 4 * P),
                        MemoryRange('module', 0x10004000, 2 * P),
                        MemoryRange('framebuffer', 0xfffff000, P))
        self.assertEqual(validate_memory_layout(backed, reservations), reservations)
        self.assertEqual(reservations[-1].end, 1 << 32)

    def test_contiguous_backing_can_cover_one_reservation(self):
        backed = (MemoryRange('ram-a', 0x20000000, 2 * P),
                  MemoryRange('ram-b', 0x20002000, 2 * P))
        reserved = (MemoryRange('module', 0x20001000, 2 * P),)
        self.assertEqual(validate_memory_layout(backed, reserved), reserved)

    def test_rejects_unbacked_pages_and_gap_between_backing_segments(self):
        backed = (MemoryRange('ram-a', 0x30000000, 2 * P),
                  MemoryRange('ram-b', 0x30003000, 2 * P))
        for reservation in (MemoryRange('before', 0x2ffff000, P),
                            MemoryRange('gap', 0x30001000, 3 * P),
                            MemoryRange('after', 0x30004000, 2 * P)):
            with self.subTest(reservation=reservation.name), self.assertRaises(ValueError):
                validate_memory_layout(backed, (reservation,))

    def test_rejects_allocator_module_and_framebuffer_overlap(self):
        backed = (MemoryRange('ram', 0x40000000, 16 * P),)
        for reservations in (
                (MemoryRange('allocator', 0x40000000, 8 * P),
                 MemoryRange('module', 0x40007000, P)),
                (MemoryRange('module', 0x40008000, 2 * P),
                 MemoryRange('framebuffer', 0x40009000, 2 * P))):
            with self.subTest(reservations=reservations), self.assertRaisesRegex(ValueError, 'overlap'):
                validate_memory_layout(backed, reservations)
        with self.assertRaisesRegex(ValueError, 'overlap'):
            validate_memory_layout((MemoryRange('ram-a', 0x40000000, 2 * P),
                                    MemoryRange('ram-b', 0x40001000, 2 * P)), ())

    def test_rejects_overflow_zero_and_non_u32_values(self):
        good = (MemoryRange('ram', 0, 4 * P),)
        bad = (MemoryRange('zero', 0, 0),
               MemoryRange('negative', -P, P),
               MemoryRange('start-overflow', 1 << 32, P),
               MemoryRange('end-overflow', 0xfffff000, 2 * P),
               MemoryRange('size-overflow', 0, 1 << 32),
               MemoryRange('bool-address', True, P),
               MemoryRange('bool-size', 0, True),
               MemoryRange('float-address', 0.0, P))
        for item in bad:
            with self.subTest(item=item.name), self.assertRaises(ValueError):
                validate_memory_layout(good, (item,))
            with self.subTest(backing=item.name), self.assertRaises(ValueError):
                validate_memory_layout((item,), ())

    def test_rejects_unaligned_ranges_names_and_page_size(self):
        good = (MemoryRange('ram', 0x50000000, 4 * P),)
        for item in (MemoryRange('unaligned-base', 0x50000001, P),
                     MemoryRange('unaligned-size', 0x50000000, P - 1),
                     MemoryRange('', 0x50000000, P),
                     MemoryRange(' padded ', 0x50000000, P),
                     MemoryRange(None, 0x50000000, P)):
            with self.subTest(item=item), self.assertRaises(ValueError):
                validate_memory_layout(good, (item,))
        for page_size in (0, -P, 1, P // 2, 3, True, 1 << 33, '4096'):
            with self.subTest(page_size=page_size), self.assertRaises(ValueError):
                validate_memory_layout(good, (), page_size=page_size)

    def test_rejects_duplicate_names_across_both_sets_and_bad_container(self):
        good = (MemoryRange('ram', 0x60000000, 8 * P),)
        for reservations in (
                (MemoryRange('ram', 0x60000000, P),),
                (MemoryRange('module', 0x60000000, P),
                 MemoryRange('module', 0x60001000, P))):
            with self.subTest(reservations=reservations), self.assertRaisesRegex(ValueError, 'Duplicate'):
                validate_memory_layout(good, reservations)
        with self.assertRaisesRegex(ValueError, 'Duplicate'):
            validate_memory_layout((good[0], MemoryRange('ram', 0x60008000, P)), ())
        for backing, reservations in (((), ()), (None, ()), (good, None),
                                      (good, (("module", 0x60000000, P),))):
            with self.subTest(backing=backing, reservations=reservations), self.assertRaises(ValueError):
                validate_memory_layout(backing, reservations)


if __name__ == '__main__':
    unittest.main()
