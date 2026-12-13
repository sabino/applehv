"""Original register checkpoint fixtures; no private kernel bytes."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from decode_pinephone_mmu_trace import interpret
from test_pinephone_xnu_console import journal


def snapshot(stage, values):
    return [(1, stage)] + [(3, half) for value in values
                          for half in (value & 0xffff, value >> 16)]


def fixture(after=0x00c0380d):
    return ([(1, 100), (1, 110), (1, 111)] +
            snapshot(113, [0x00c00800, 0x506c0000, 0x506c0000, 2, 0]) +
            snapshot(112, [after]))


class MmuTraceTests(unittest.TestCase):
    def test_records_registers_without_inventing_physical_execution(self):
        result = interpret(journal(fixture(), latest=112))
        self.assertTrue(result['mmu_enable_confirmed'])
        self.assertEqual(result['before_mmu']['registers']['ttbr0'], 0x506c0000)
        self.assertEqual(result['virtual_entry']['registers']['sctlr'], 0x00c0380d)
        self.assertFalse(result['physical_execution_inferred'])
        self.assertFalse(result['recovery_assessed'])
        self.assertFalse(result['os_boot_inferred'])

    def test_missing_partial_duplicate_or_disabled_is_not_confirmed(self):
        cases = [fixture()[:-3], fixture()[:-1], fixture(after=0x00c0380c),
                 fixture() + snapshot(112, [1]), [(1, 100), (1, 110), (1, 111)]]
        for events in cases:
            with self.subTest(events=events):
                self.assertFalse(interpret(journal(events))['mmu_enable_confirmed'])
        result = interpret(journal(fixture()[:-1]))
        self.assertFalse(result['virtual_entry']['complete'])
        self.assertIsNone(result['virtual_entry']['registers'])

    def test_torn_or_out_of_order_registers_are_not_confirmed(self):
        self.assertFalse(interpret(journal(fixture(), torn=6))['mmu_enable_confirmed'])
        events = fixture(); events[1], events[2] = events[2], events[1]
        self.assertFalse(interpret(journal(events))['mmu_enable_confirmed'])
        events = fixture(); events[4] = (3, 0x10000)
        self.assertFalse(interpret(journal(events))['mmu_enable_confirmed'])

    def test_cleanup_requires_zero_descriptors_and_later_checkpoint(self):
        events = fixture() + snapshot(114, [0, 0]) + [(1, 115)]
        result = interpret(journal(events, latest=115))
        self.assertTrue(result['low_journal_unmapped_confirmed'])
        self.assertTrue(result['early_globals_checkpoint_confirmed'])
        self.assertFalse(result['os_boot_inferred'])
        for descriptors in ([1, 0], [0, 0x12013]):
            events = fixture() + snapshot(114, descriptors) + [(1, 115)]
            result = interpret(journal(events, latest=115))
            self.assertFalse(result['low_journal_unmapped_confirmed'])
            self.assertFalse(result['early_globals_checkpoint_confirmed'])
        for tail in ([(1, 114), (1, 115)],
                     [(1, 115)] + snapshot(114, [0, 0]),
                     snapshot(114, [0, 0]) + [(1, 115), (1, 115)]):
            result = interpret(journal(fixture() + tail))
            self.assertFalse(result['early_globals_checkpoint_confirmed'])

    def test_cpu_checkpoint_requires_prior_globals_and_cleanup(self):
        prefix = fixture() + snapshot(114, [0, 0])
        for tail, expected in (([(1, 115), (1, 116)], True),
                               ([(1, 116)], False),
                               ([(1, 116), (1, 115)], False),
                               ([(1, 115), (1, 116), (1, 116)], False)):
            result = interpret(journal(prefix + tail))
            self.assertEqual(result['cpu_bootstrap_checkpoint_confirmed'], expected)

    def test_vm_return_requires_complete_ordered_initialization_path(self):
        prefix = fixture() + snapshot(114, [0, 0]) + [(1, 115), (1, 116)]
        for tail, expected in (([(1, 117), (1, 118)], True),
                               ([(1, 118)], False),
                               ([(1, 118), (1, 117)], False),
                               ([(1, 117), (1, 118), (1, 118)], False)):
            result = interpret(journal(prefix + tail))
            self.assertEqual(result['vm_init_return_checkpoint_confirmed'], expected)


if __name__ == '__main__':
    unittest.main()
