"""Boundaries for staging and classifying exact-build entry experiments."""
import struct
import tempfile
from pathlib import Path
import unittest

from scripts.capture_ipod_kernel_handoff import parse_gdb, validate_live_tree
from scripts.run_pinephone_kernel_entry import (
    ENTRY_PA, ENTRY_VA, PHYS_BASE, QEMU_DTB_PA, QEMU_RAM_END, VIRT_BASE,
    classify_trace, relocate_bootargs, stage_segments)
from tests.test_device_tree import node
from applehv.kernel_entry import CONTRACTS, select_contract


class KernelEntryTest(unittest.TestCase):
    def test_build_selection_requires_the_exact_content_hash(self):
        for build, contract in CONTRACTS.items():
            self.assertIs(select_contract(contract.kernel_sha256), contract)
            self.assertIs(select_contract(contract.kernel_sha256, build), contract)
        for digest, build in [('0' * 64, None),
                              (CONTRACTS['7E18'].kernel_sha256, '4A102'),
                              (CONTRACTS['4A102'].kernel_sha256, 'future')]:
            with self.subTest(build=build):
                with self.assertRaises(ValueError):
                    select_contract(digest, build)

    def test_new_entry_uses_larger_layout_without_moving_old_layout(self):
        contract = CONTRACTS['7E18']
        args = bytearray(4096)
        struct.pack_into('<5I', args, 0, 0x40001, 0xc0000000,
                         0x08000000, 0x07400000, 0x08670000)
        original = bytes(args)
        new, tree, bootargs, table = relocate_bootargs(
            original, 38740, 0x7d1000, contract)
        self.assertEqual(struct.unpack_from('<HH', new), (1, 6))
        self.assertEqual((tree, bootargs, table),
                         (0x507d4000, 0x507e0000, 0x507e4000))
        self.assertEqual(contract.table_bytes, 0x9000)
        self.assertLessEqual(table + contract.table_bytes, 0x57400000)
        self.assertEqual(struct.unpack_from('<I', new, 0x30)[0], 0xc07d4000)
        self.assertEqual(bytes(args), original)
        for size in (0, -1, contract.max_staged_bytes + 1):
            with self.assertRaises(ValueError):
                relocate_bootargs(original, 38740, size, contract)
        with self.assertRaises(ValueError):
            relocate_bootargs(original, 38740, 0x7d1000)

    def test_new_segments_accept_empty_markers_but_require_file_backed_entry(self):
        contract = CONTRACTS['7E18']
        text = {'command': 1, 'name': '__TEXT',
                'vmaddr': contract.entry_virtual, 'vmsize': 16,
                'fileoff': 0, 'filesize': 4}
        marker = dict(text, name='__LAST', vmsize=0, filesize=0)
        staged = stage_segments(b'TEST', [text, marker], contract)
        self.assertEqual(staged[contract.entry_virtual - VIRT_BASE:][-16:],
                         b'TEST' + bytes(12))
        self.assertEqual(stage_segments(b'TEST', [text, dict(
            marker, vmaddr=contract.entry_virtual + 8)], contract), staged)
        for segments in ([marker], [dict(text, filesize=0)],
                         [dict(text, vmaddr=contract.entry_virtual + 4)]):
            with self.assertRaises(ValueError):
                stage_segments(b'TEST', segments, contract)

    def test_new_trace_never_credits_the_old_build_checkpoints(self):
        contract = CONTRACTS['7E18']
        trace = ('IN:\n0x50069040: entry\n0xc02096ec: arm_init\n'
                 '0xc0062d60: arm_vm_init\n'
                 'unsupported AArch32 system register cp:15 opc1:0 crn:15 crm:2 opc2:4\n'
                 '0xc0209938: read\nTaking exception 1 [Undefined Instruction]\n')
        result = classify_trace(trace, contract)
        self.assertTrue(result['entry_executed'])
        self.assertTrue(result['arm_init_executed'])
        self.assertTrue(result['arm_vm_init_executed'])
        self.assertTrue(result['ppmr_undefined'])
        self.assertFalse(classify_trace(trace)['entry_executed'])
        self.assertFalse(classify_trace(trace.replace('0xc02096ec', '0xc01a27bc'),
                                        contract)['arm_init_executed'])

    def test_segment_staging_preserves_entry_and_zero_fills_bss(self):
        data = b'A' * 12 + b'B' * 4
        segment = {'command': 1, 'name': '__TEXT',
                   'vmaddr': ENTRY_VA - 12, 'vmsize': 32,
                   'fileoff': 0, 'filesize': len(data)}
        staged = stage_segments(data, [segment])
        self.assertEqual(staged[ENTRY_VA - VIRT_BASE:ENTRY_VA - VIRT_BASE + 4], b'BBBB')
        self.assertEqual(staged[-16:], bytes(16))
        for broken in ([segment, dict(segment, name='__DATA')],
                       [dict(segment, fileoff=1)],
                       [dict(segment, vmaddr=0)]):
            with self.subTest(broken=broken):
                with self.assertRaises(ValueError):
                    stage_segments(data, broken)

    def test_layout_expands_for_phone_device_tree_without_overlap(self):
        args = bytearray(4096)
        struct.pack_into('<5I', args, 0, 0x40001, 0xc0000000,
                         0x08000000, 0x07400000, 0x08670000)
        original = bytes(args)
        ipod, ipod_dt, ipod_args, ipod_table = relocate_bootargs(
            original, 32040, 0x663520)
        phone, phone_dt, phone_args, phone_table = relocate_bootargs(
            original, 35816, 0x663520)
        self.assertEqual((ipod_dt, ipod_args, ipod_table),
                         (0x50664000, 0x5066c000, 0x50670000))
        self.assertEqual((phone_dt, phone_args, phone_table),
                         (0x50664000, 0x50670000, 0x50674000))
        self.assertEqual(struct.unpack_from('<I', phone, 0x30)[0], 0xc0664000)
        self.assertEqual(struct.unpack_from('<I', phone, 0x34)[0], 35816)
        self.assertEqual(struct.unpack_from('<I', phone, 0x10)[0], phone_table)
        self.assertEqual(struct.unpack_from('<I', ipod, 0x08)[0], PHYS_BASE)
        self.assertLess(QEMU_DTB_PA, PHYS_BASE)
        self.assertLess(PHYS_BASE + struct.unpack_from('<I', phone, 0x0c)[0],
                        QEMU_RAM_END)
        self.assertEqual(original, bytes(args))
        with self.assertRaises(ValueError):
            relocate_bootargs(original[:-1], 32040, 0x663520)

    def test_trace_requires_entry_and_ordered_ppmr_fault(self):
        trace = (f'IN:\n{ENTRY_PA:#x}: entry\n0xc01a27bc: arm_init\n'
                 'unsupported AArch32 system register cp:15 opc1:0 crn:15 crm:2 opc2:4\n'
                 '0xc01a2a04: read\nTaking exception 1 [Undefined Instruction]\n'
                 '...with DFSR 0x5 DFAR 0x30\n')
        result = classify_trace(trace)
        self.assertTrue(result['entry_executed'])
        self.assertTrue(result['arm_init_executed'])
        self.assertTrue(result['ppmr_undefined'])
        self.assertEqual(result['data_abort']['dfar'], '0x30')
        self.assertFalse(classify_trace(trace.replace('0xc01a27bc:', 'missing:'))[
            'arm_init_executed'])
        self.assertFalse(classify_trace(trace.replace(
            'Taking exception 1 [Undefined Instruction]', 'no exception'))[
                'ppmr_undefined'])

    def test_reference_capture_requires_registers_and_bootargs(self):
        gdb = ('Breakpoint 1, 0x080607ec in ?? ()\n'
               'r0 0x866c000\npc 0x80607ec\ncpsr 0x1d3\n'
               'TTBR0 0x180fc000\nTTBR1 0x0\nTTBCR 0x0\n'
               'SCTLR 0xc50878\nDACR 0x3\n')
        args = bytearray(4096)
        struct.pack_into('<5I', args, 0, 0x40001, 0xc0000000,
                         0x08000000, 0x07400000, 0x08670000)
        self.assertEqual(parse_gdb(gdb, bytes(args))['registers']['cpsr'], '0x1d3')
        with self.assertRaises(ValueError):
            parse_gdb(gdb.replace('cpsr 0x1d3', 'cpsr 0x13'), bytes(args))

    def test_live_tree_capture_uses_bootargs_mapping_and_exact_length(self):
        args = bytearray(4096)
        struct.pack_into('<2I', args, 0x30, 0xc0664000, 0x7d28)
        cpu = node((('device_type', b'cpu\0'),
                    ('timebase-frequency', struct.pack('<I', 6000000))))
        baseline = node((('name', b'root\0'),), (cpu,))
        filler_size = 0x7d28 - len(baseline) - 36
        tree = node((('name', b'root\0'),
                     ('fixture-padding', bytes(filler_size))), (cpu,))
        self.assertEqual(len(tree), 0x7d28)
        result = validate_live_tree(bytes(args), tree)
        self.assertEqual(result['device_tree_physical'], '0x8664000')
        self.assertEqual(result['cpu_frequencies_hz']['timebase-frequency'],
                         6000000)
        with self.assertRaises(ValueError):
            validate_live_tree(bytes(args), tree[:-1])
        struct.pack_into('<I', args, 0x30, 0xc0668000)
        with self.assertRaises(ValueError):
            validate_live_tree(bytes(args), tree)

    def test_existing_evidence_directory_is_not_overwritten(self):
        from scripts.capture_ipod_kernel_handoff import run as capture_run
        from scripts.run_pinephone_kernel_entry import run
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp)
            for name in ('qemu', 'kernel', 'args', 'tree', 'dtb',
                         'bootrom', 'iboot', 'nor'):
                (base / name).write_bytes(b'x')
            (base / 'nand').mkdir()
            out = base / 'evidence'
            out.mkdir()
            marker = out / 'marker'
            marker.write_text('keep')
            with self.assertRaises(FileExistsError):
                run(*(base / name for name in
                      ('qemu', 'kernel', 'args', 'tree', 'dtb')), out)
            with self.assertRaises(FileExistsError):
                capture_run(*(base / name for name in
                              ('qemu', 'bootrom', 'iboot', 'nand', 'nor')), out)
            self.assertEqual(marker.read_text(), 'keep')


if __name__ == '__main__':
    unittest.main()
