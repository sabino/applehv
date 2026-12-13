"""Synthetic boot records catch load/allocator/scanout conflicts."""
import struct
import unittest

from applehv.memory_layout import MemoryRange
from applehv.pinephone_boot_layout import validate_boot_layout


def fixture():
    record = bytearray(4096)
    struct.pack_into('<14I', record, 0, 0x00040001, 0xc0000000, 0x50000000,
                     0x07400000, 0x506c0000, 0x47c00000, 0, 2880, 720,
                     1440, 32, 0, 0xc0670000, 0x72bc)
    loads = (MemoryRange('kernel', 0x50000000, 0x670000),
             MemoryRange('device-tree', 0x50670000, 0x8000),
             MemoryRange('bootargs', 0x50678000, 0x1000),
             MemoryRange('adapters', 0x50680000, 0x40000))
    return record, loads


class PinephoneBootLayoutTests(unittest.TestCase):
    def test_valid_separate_arenas_and_initial_tables(self):
        record, loads = fixture()
        result = validate_boot_layout(record, 0x5b8000, loads)
        self.assertTrue(result['passed'])
        self.assertFalse(result['physical_execution_proven'])
        self.assertEqual(result['scanout']['base'], 0x47c00000)
        self.assertEqual(result['initial_tables']['start'], 0x506c0000)
        base_fdt = next(item for item in result['reservations']
                        if item['name'] == 'qemu-runtime-fdt-window')
        self.assertEqual((base_fdt['start'], base_fdt['size']),
                         (0x40000000, 0x80000))
        initializer = next(item for item in result['reservations']
                           if item['name'] == 'initializer-image-and-heap')
        self.assertEqual((initializer['start'], initializer['size']),
                         (0x40080000, 0x2f80000))
        staging = next(item for item in result['reservations']
                       if item['name'] == 'uboot-staging-window')
        self.assertEqual((staging['start'], staging['size']),
                         (0x4fa00000, 0x600000))
        uboot = next(item for item in result['reservations']
                     if item['name'] == 'uboot-proper-image-window')
        self.assertEqual((uboot['start'], uboot['size']),
                         (0x4a000000, 0x100000))

    def test_rejects_stale_geometry_and_arena(self):
        record, loads = fixture()
        for offset, value in ((0x14, 0x57e00000), (0x1c, 1280),
                              (0x20, 320), (0x24, 480), (0x28, 16),
                              (0x08, 0x40000000), (0x0c, 0x8000000),
                              (0x30, 0xc0680000), (0x34, 0x8001),
                              (0x10, 0x506c1000)):
            changed = bytearray(record)
            struct.pack_into('<I', changed, offset, value)
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                validate_boot_layout(changed, 0x5b8000, loads)

    def test_rejects_initializer_and_staged_load_conflicts(self):
        record, loads = fixture()
        for extent in (True, 0, 0x3000000):
            with self.assertRaises(ValueError):
                validate_boot_layout(record, extent, loads)
        for added in (MemoryRange('overlap', 0x50678000, 0x1000),
                      MemoryRange('tables-clobber', 0x506c0000, 0x1000),
                      MemoryRange('late-load', 0x506d0000, 0x1000),
                      MemoryRange('outside-xnu', 0x47c00000, 0x1000)):
            with self.subTest(name=added.name), self.assertRaises(ValueError):
                validate_boot_layout(record, 0x5b8000, (*loads, added))
        with self.assertRaises(ValueError):
            validate_boot_layout(record, 0x5b8000, loads[1:])

    def test_gic_load_must_have_its_own_slot_before_initial_tables(self):
        record, _ = fixture()
        struct.pack_into('<I', record, 0x10, 0x506e0000)
        common = (MemoryRange('kernel', 0x50000000, 0x670000),
                  MemoryRange('device-tree', 0x50670000, 0x8000),
                  MemoryRange('bootargs', 0x50678000, 0x1000))
        timer = MemoryRange('timer', 0x506d0000, 0x1000)
        gic = MemoryRange('gic', 0x506d8000, 0x8000)
        result = validate_boot_layout(record, 0x5b8000,
                                      (*common, timer, gic))
        self.assertTrue(result['passed'])
        self.assertEqual(result['initial_tables']['start'], 0x506e0000)

        with self.assertRaisesRegex(ValueError, 'overlap'):
            validate_boot_layout(record, 0x5b8000,
                                 (*common,
                                  MemoryRange('timer', 0x506d0000, 0x10000),
                                  gic))
        with self.assertRaisesRegex(ValueError, 'overlap'):
            validate_boot_layout(record, 0x5b8000,
                                 (*common, timer,
                                  MemoryRange('gic', 0x506e0000, 0x8000)))


if __name__ == '__main__':
    unittest.main()
