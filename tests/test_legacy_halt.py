"""Synthetic images and ARM execution of the original final-halt adapter."""
import copy
import hashlib
import json
from pathlib import Path
import shutil
import struct
import tempfile
import unittest
from unittest.mock import patch

from applehv.legacy_halt_bindings import TABLE, verify_legacy_halt
from scripts.build_pinephone_4a102_final_halt import ROOT, build
from scripts.patch_pinephone_xnu_psci_restart import thumb_branch


def fixture(profile):
    table = json.loads(TABLE.read_text()); spec = table['profiles'][profile]
    images = {name: bytearray(record['bytes']) for name, record in spec['images'].items()}
    offset = spec['symbols']['halt']['address'] & ~1
    images['kernel'][offset - 0xc0000000:offset - 0xc0000000 + 4] = thumb_branch(
        offset, spec['symbols']['restart']['address'])
    for name, blob in images.items():
        spec['images'][name]['sha256'] = hashlib.sha256(blob).hexdigest()
    bases = {'kernel': 0xc0000000, 'storage': 0xc0680000, 'timer': 0xc06d0000,
             'audio': 0xc06b0000}
    for symbol in spec['symbols'].values():
        off = (symbol['address'] & ~1) - bases[symbol['image']]
        symbol['prefix_sha256'] = hashlib.sha256(images[symbol['image']][off:off + 16]).hexdigest()
    if profile == 'm68ap':
        spec['bsd_prologue_sha256'] = hashlib.sha256(images['kernel'][0xfd58c:0xfd594]).hexdigest()
    return table, spec, images


class LegacyHaltGuardTests(unittest.TestCase):
    def test_each_profile_accepts_only_its_exact_images_and_callable_abi(self):
        for name in ('m68ap', 'n45ap'):
            table, spec, images = fixture(name)
            with tempfile.TemporaryDirectory() as folder:
                path = Path(folder) / 'bindings.json'; path.write_text(json.dumps(table))
                self.assertEqual(verify_legacy_halt(name, images, table=path), spec)
                for image in images:
                    bad = copy.deepcopy(images); bad[image][-1] ^= 1
                    with self.assertRaisesRegex(ValueError, 'image differs'):
                        verify_legacy_halt(name, bad, table=path)
                table['profiles'][name]['symbols']['rsb_byte']['address'] |= 1
                path.write_text(json.dumps(table))
                with self.assertRaisesRegex(ValueError, 'instruction state differs'):
                    verify_legacy_halt(name, images, table=path)

    def test_occupied_slot_and_stale_mapping_pointer_rejected(self):
        for off in (0x7c00, 0xfe58):
            table, _, images = fixture('m68ap'); images['timer'][off] = 1
            # Keep full-image and prefix guards fresh so the structural guard
            # is exercised rather than hiding behind a checksum failure.
            table['profiles']['m68ap']['images']['timer']['sha256'] = hashlib.sha256(images['timer']).hexdigest()
            with tempfile.TemporaryDirectory() as folder:
                path = Path(folder) / 'bindings.json'; path.write_text(json.dumps(table))
                with self.assertRaisesRegex(ValueError, 'occupied|pointer differs'):
                    verify_legacy_halt('m68ap', images, table=path)


@unittest.skipUnless(shutil.which('clang') and shutil.which('ld.lld'), 'ARM compiler unavailable')
class LegacyHaltArmTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            import unicorn
        except ImportError:
            raise unittest.SkipTest('Unicorn ARM execution unavailable')
        cls.unicorn = unicorn
        cls.temp = tempfile.TemporaryDirectory(prefix='legacy-halt-fixture-', dir=ROOT / 'work')
        root = Path(cls.temp.name); source = root / 'synthetic'; source.mkdir()
        _, cls.spec, images = fixture('m68ap')
        for name, data in images.items():
            (source / (name + '.bin')).write_bytes(data)
        cls.out = root / 'build'
        with patch('scripts.build_pinephone_4a102_final_halt.verify_legacy_halt', return_value=cls.spec):
            cls.report = build('m68ap', source, cls.out)
        cls.payload = (cls.out / 'halt.bin').read_bytes()

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def execute(self, operation=0, drain_error=0, read_ok=True, write_ok=True, irq_mask=False,
                bsd_bridge=False, camera_ok=True, foreign_return=False, run_grace=False,
                cleanup_ready=True):
        from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC,
                                      UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                                      UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8,
                                      UC_ARM_REG_R9, UC_ARM_REG_SP)
        u = self.unicorn.Uc(self.unicorn.UC_ARCH_ARM, self.unicorn.UC_MODE_ARM)
        for start, size in ((0xc0020000, 4096), (0xc00fd000, 4096), (0xc0680000, 65536),
                            (0xc06b0000, 65536), (0xc06d0000, 65536),
                            (0xe1000000, 8192), (0xe2000000, 8192), (0xe3000000, 16384)):
            u.mem_map(start, size)
        u.mem_write(0xc06d7c00, self.payload)
        u.mem_write(self.spec['pio_pointer'], struct.pack('<I', 0xe1000000))
        u.mem_write(self.spec['rsb_pointer'], struct.pack('<I', 0xe2000400))
        u.mem_write(0xe1000900, struct.pack('<I', 0x100))
        u.mem_write(0xe100090c, struct.pack('<I', 0x7ff))
        u.mem_write(0xe2000800, struct.pack('<I', 0x155))
        phase = int(self.report['symbols']['ahv_legacy_bsd_phase'], 16)
        entry = int(self.report['symbols']['ahv_legacy_bsd_entry'], 16)
        u.mem_write(phase, struct.pack('<I', 0 if bsd_bridge or not cleanup_ready else 2))
        u.reg_write(UC_ARM_REG_SP, 0xe3003ff0); u.reg_write(UC_ARM_REG_R9, 0x11223344)
        u.reg_write(UC_ARM_REG_R8, 0x55667788)
        u.reg_write(UC_ARM_REG_CPSR, 0x13 | (0x80 if irq_mask else 0))
        u.reg_write(UC_ARM_REG_R0, operation)
        if bsd_bridge:
            u.reg_write(UC_ARM_REG_R0, 1); u.reg_write(UC_ARM_REG_R1, 8); u.reg_write(UC_ARM_REG_R2, 0x1234)
        events = []; done = []
        targets = {record['address'] & ~1: name for name, record in self.spec['symbols'].items()
                   if name in ('drain', 'rsb_byte', 'print', 'restart', 'camera_boot')}
        targets[0xc00fd594] = 'stock_bsd_body'
        targets[int(self.report['symbols']['ahv_legacy_counter'], 16)] = 'counter'
        counter_reads = []
        def return_to_c(value):
            lr = u.reg_read(UC_ARM_REG_LR)
            cpsr = u.reg_read(UC_ARM_REG_CPSR)
            u.reg_write(UC_ARM_REG_CPSR, (cpsr & ~0x20) | (0x20 if lr & 1 else 0))
            u.reg_write(UC_ARM_REG_R0, value); u.reg_write(UC_ARM_REG_PC, lr)
        def callback(cpu, address, size, context):
            kind = targets.get(address)
            if kind == 'counter':
                counter_reads.append(True)
                return_to_c(0 if len(counter_reads)==1 else 24000000)
            elif kind == 'restart':
                events.append(('restart', u.reg_read(UC_ARM_REG_R0))); done.append(True); u.emu_stop()
            elif kind == 'camera_boot':
                events.append(('camera_cleanup',))
                if camera_ok:
                    # The accepted wrapper tail-calls _boot after successful
                    # gated camera/USB cleanup, retaining our exact owned LR.
                    if foreign_return:
                        u.reg_write(UC_ARM_REG_LR, 0xc06d9001)
                    u.reg_write(UC_ARM_REG_CPSR, u.reg_read(UC_ARM_REG_CPSR) | 0x20)
                    u.reg_write(UC_ARM_REG_PC, entry | 1)
                else:
                    return_to_c(0)
            elif kind == 'stock_bsd_body':
                self.assertEqual(tuple(u.reg_read(reg) for reg in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2)),
                                 (1, 8, 0x1234))
                self.assertEqual(u.reg_read(UC_ARM_REG_SP), 0xe3003fd0)
                self.assertEqual(u.reg_read(UC_ARM_REG_R7), 0xe3003fe0)
                self.assertEqual(u.reg_read(UC_ARM_REG_R6), 0x55667788)
                events.append(('stock_bsd_body',))
                # Model completed stock sync/unmount before final PE halt.
                u.reg_write(UC_ARM_REG_R0, 0)
                u.reg_write(UC_ARM_REG_PC, 0xc06d7c01)
            elif kind == 'drain':
                events.append(('drain', bool(u.reg_read(UC_ARM_REG_CPSR) & 0x80)))
                return_to_c(drain_error)
            elif kind == 'rsb_byte':
                command, reg, ptr = (u.reg_read(n) for n in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2))
                masked = bool(u.reg_read(UC_ARM_REG_CPSR) & 0x80)
                if command == 0x8b:
                    events.append(('read', reg, masked)); u.mem_write(ptr, b'\x05'); return_to_c(int(read_ok))
                else:
                    events.append(('write', reg, bytes(u.mem_read(ptr, 1))[0], masked)); return_to_c(int(write_ok))
            elif kind == 'print':
                text = bytes(u.mem_read(u.reg_read(UC_ARM_REG_R0), 96)).split(b'\0')[0]
                if b'halt: error=' in text:
                    events.append(('result', u.reg_read(UC_ARM_REG_R1), u.reg_read(UC_ARM_REG_R2)))
                    if run_grace and u.reg_read(UC_ARM_REG_R1)==0:
                        return_to_c(0)
                    else:
                        done.append(True); u.emu_stop()
                elif b'poweroff did not complete' in text:
                    events.append(('poweroff_not_completed', len(counter_reads)))
                    done.append(True); u.emu_stop()
                elif b'pre-BSD cleanup rejected' in text:
                    events.append(('cleanup_rejected',)); done.append(True); u.emu_stop()
                else:
                    return_to_c(0)
        u.hook_add(self.unicorn.UC_HOOK_CODE, callback)
        u.emu_start((entry | 1) if bsd_bridge else 0xc06d7c01, 0, count=10000)
        self.assertTrue(done, 'Native halt did not reach a bounded diagnostic result')
        self.assertEqual(u.reg_read(UC_ARM_REG_R9), 0x11223344)
        return events, u

    def test_final_halt_drains_before_masked_preserving_pmic_request(self):
        events, u = self.execute()
        self.assertEqual(events[:3], [('drain', False), ('read', 0x32, True), ('write', 0x32, 0x85, True)])
        self.assertEqual(events[-1][1], 0)
        self.assertEqual(struct.unpack('<I', u.mem_read(0xe100090c, 4))[0], 0x3ff)
        self.assertEqual(struct.unpack('<I', u.mem_read(0xe2000800, 4))[0], 0x105)
        self.assertLessEqual(self.report['payload_bytes'], 1024)

    def test_failed_drain_or_masked_entry_never_writes_pmic(self):
        for args in ({'drain_error': 7}, {'irq_mask': True}, {'read_ok': False},
                     {'cleanup_ready': False}):
            events, _ = self.execute(**args)
            self.assertFalse(any(event[0] == 'write' for event in events))
            self.assertNotEqual(events[-1][1], 0)

    def test_other_operations_keep_accepted_dispatcher(self):
        for op in (1, 2, 3, 5):
            events, _ = self.execute(operation=op)
            self.assertEqual(events, [('restart', op)])

    def test_manual_bsd_entry_joins_camera_before_stock_shutdown(self):
        events, _ = self.execute(bsd_bridge=True)
        self.assertEqual(events[:5], [('camera_cleanup',), ('stock_bsd_body',),
                                     ('drain', False), ('read', 0x32, True),
                                     ('write', 0x32, 0x85, True)])

    def test_failed_or_foreign_cleanup_cannot_start_stock_shutdown(self):
        for options in ({'camera_ok': False}, {'foreign_return': True}, {'irq_mask': True}):
            events, _ = self.execute(bsd_bridge=True, **options)
            expected = [('cleanup_rejected',)] if options.get('irq_mask') else [
                ('camera_cleanup',), ('cleanup_rejected',)]
            self.assertEqual(events, expected)

    def test_completed_request_reports_if_power_remains_after_grace(self):
        events, _ = self.execute(run_grace=True)
        self.assertEqual(events[-2:], [('result', 0, 1), ('poweroff_not_completed', 2)])
