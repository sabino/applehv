"""Driver reservations must stay disjoint from XNU allocation and old loads."""
import copy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from types import SimpleNamespace

from applehv.kernel_entry import CONTRACTS
from applehv.memory_layout import MemoryRange
from applehv.native_driver_regions import (
    relocate_cpu_table_guard, reserve_bootargs, select_regions, validate_regions,
    virtual_slot)
from applehv.pinephone_boot_layout import validate_boot_layout
from scripts import build_pinephone_xnu_native_buttons as buttons


SHA = CONTRACTS['7E18'].kernel_sha256


def fixture():
    record = bytearray(4096)
    struct.pack_into('<14I', record, 0, 0x00060001, 0xc0000000, 0x50000000,
                     0x07400000, 0x50840000, 0x47c00000, 1, 2880, 720,
                     1440, 32, 0, 0xc07d4000, 0x1a44)
    loads = (MemoryRange('kernel', 0x50000000, 0x7d1000),
             MemoryRange('device-tree', 0x507d4000, 0x2000),
             MemoryRange('bootargs', 0x507e0000, 0x1000),
             MemoryRange('restart-trace', 0x507dc000, 0x4000),
             MemoryRange('timer', 0x50800000, 0x10000),
             MemoryRange('storage', 0x50810000, 0x10000),
             MemoryRange('aes', 0x50820000, 0x10000),
             MemoryRange('policy', 0x50830000, 0x10000))
    return record, loads


class NativeDriverRegionTests(unittest.TestCase):
    def test_cpu_table_binding_moves_only_its_guarded_literal(self):
        plan = select_regions(SHA, '7E18')
        policy = bytearray(65536)
        for offset in (0x1944, 0x1950, 0x4658):
            struct.pack_into('<I', policy, offset, plan['old_first_free'])
        guard = plan['cpu_table_guard']
        guard['policy_sha256'] = hashlib.sha256(policy).hexdigest()
        guard['prefix_sha256'] = hashlib.sha256(policy[0x4658:0x4668]).hexdigest()
        result = relocate_cpu_table_guard(policy, plan)
        self.assertEqual(struct.unpack_from('<I', result, 0x4658)[0],
                         plan['first_free'])
        self.assertEqual(result[:0x4658], policy[:0x4658])
        self.assertEqual(result[0x465c:], policy[0x465c:])
        changed = bytearray(policy); changed[-1] = 1
        for blob in (changed, policy[:-1], result):
            with self.assertRaisesRegex(ValueError, 'binding differs'):
                relocate_cpu_table_guard(blob, plan)
        guard['prefix_sha256'] = '0' * 64
        with self.assertRaisesRegex(ValueError, 'binding differs'):
            relocate_cpu_table_guard(policy, plan)

    def test_cpu_table_binding_metadata_is_complete(self):
        original = select_regions(SHA, '7E18')
        for key, value in (('offset', 0x1950), ('policy_bytes', True),
                           ('policy_sha256', 'invalid')):
            plan = copy.deepcopy(original)
            plan['cpu_table_guard'][key] = value
            with self.assertRaisesRegex(ValueError, 'CPU table guard'):
                validate_regions(plan, SHA, '7E18')

    def test_reserved_slots_and_allocator_frontier_preserve_boot_record(self):
        plan = select_regions(SHA, '7E18')
        self.assertEqual(virtual_slot(plan, 'input'), (0xc0840000, 0xc0850000))
        self.assertEqual(virtual_slot(plan, 'camera'), (0xc0850000, 0xc0860000))
        self.assertEqual(virtual_slot(plan, 'usb'), (0xc0860000, 0xc0880000))
        record, loads = fixture()
        result = reserve_bootargs(record, plan, loads)
        self.assertEqual(struct.unpack_from('<I', result, 16)[0], 0x50900000)
        self.assertEqual(record[:16], result[:16])
        self.assertEqual(record[20:], result[20:])
        driver_loads = tuple(MemoryRange(name, slot['physical'], slot['bytes'])
                             for name, slot in plan['slots'].items())
        checked = validate_boot_layout(result, 0x5b8000, (*loads, *driver_loads),
                                       build='7E18', kernel_sha256=SHA)
        self.assertTrue(checked['passed'])
        self.assertEqual(checked['initial_tables'],
                         dict(start=0x50900000, size=0x11000))
        self.assertFalse(checked['physical_execution_proven'])

    def test_unknown_hash_and_other_build_never_select_new_ram(self):
        for sha, build in (('0' * 64, '7E18'), (SHA, '4A102'),
                           (CONTRACTS['4A102'].kernel_sha256, '4A102')):
            with self.subTest(build=build), self.assertRaises(ValueError):
                select_regions(sha, build)
        with self.assertRaisesRegex(ValueError, 'exact 7E18'):
            buttons.build(SimpleNamespace(native_region_plan=Path('unused')))

    def test_rejects_overlap_unbacked_alignment_and_missing_slots(self):
        original = select_regions(SHA, '7E18')
        cases = []
        for field, value in (('physical', 0x50840000), ('physical', 0x50850001),
                             ('bytes', True), ('bytes', 0x20000000)):
            plan = copy.deepcopy(original)
            plan['slots']['camera'][field] = value
            cases.append(plan)
        plan = copy.deepcopy(original); del plan['slots']['usb']; cases.append(plan)
        plan = copy.deepcopy(original); plan['first_free'] += 4096; cases.append(plan)
        plan = copy.deepcopy(original); plan['slots']['spare']['bytes'] -= 4096; cases.append(plan)
        plan = copy.deepcopy(original); plan['slots']['camera']['physical'] += 4096
        plan['slots']['camera']['bytes'] -= 4096; cases.append(plan)
        for plan in cases:
            with self.subTest(plan=plan), self.assertRaises(ValueError):
                validate_regions(plan, SHA, '7E18')

    def test_requires_headroom_not_just_page_alignment(self):
        plan = select_regions(SHA, '7E18')
        plan['slots']['input']['bytes'] -= 4096
        plan['slots']['camera']['physical'] -= 4096
        plan['slots']['camera']['bytes'] += 4096
        with self.assertRaisesRegex(ValueError, 'headroom'):
            validate_regions(plan, SHA, '7E18')

    def test_rejects_stale_frontier_or_loads_in_driver_and_allocator_ram(self):
        plan = select_regions(SHA, '7E18'); record, loads = fixture()
        for address in (0x50840000, 0x50880000, 0x50900000, 0x573ff000):
            with self.subTest(address=address), self.assertRaises(ValueError):
                reserve_bootargs(record, plan, (*loads, MemoryRange('bad', address, 4096)))
        for word, value in ((0, 0x40001), (4, 0x50850000), (3, 0x8000000)):
            changed = bytearray(record); struct.pack_into('<I', changed, word * 4, value)
            with self.assertRaisesRegex(ValueError, 'differs'):
                reserve_bootargs(changed, plan, loads)
        plan['first_free'] -= 0x4000
        with self.assertRaises(ValueError):
            reserve_bootargs(record, plan, loads)

    def test_complete_7e18_layout_requires_exact_identity_and_loaded_tree(self):
        record, loads = fixture()
        for sha in (None, '0' * 64):
            with self.assertRaisesRegex(ValueError, 'exact kernel'):
                validate_boot_layout(record, 0x5b8000, loads, build='7E18', kernel_sha256=sha)
        with self.assertRaises(ValueError):
            validate_boot_layout(record, 0x5b8000, loads)
        struct.pack_into('<I', record, 48, 0xc07d5000)
        with self.assertRaisesRegex(ValueError, 'device-tree'):
            validate_boot_layout(record, 0x5b8000, loads, build='7E18', kernel_sha256=SHA)

    def test_table_reader_rejects_nonobject_metadata(self):
        with tempfile.TemporaryDirectory() as folder:
            table = Path(folder) / 'regions.json'; table.write_text(json.dumps([]))
            with self.assertRaises(ValueError):
                select_regions(SHA, '7E18', table)


if __name__ == '__main__':
    unittest.main()
