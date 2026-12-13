"""Execute the original Image with synthetic MMIO, never a hardware claim."""
from pathlib import Path
import shutil
import struct
import tempfile
import unittest

from applehv.firmware_handoff import CCU, MMIO, PMIC_REGS, parse_capture
from scripts.build_pinephone_handoff_snapshot import ROOT, build

try:
    import unicorn as uc
    from unicorn import arm64_const as arm
except ImportError:
    uc = arm = None


def board_tree():
    """Original minimal PinePhone-compatible FDT, no downloaded board data."""
    value = b'pine64,pinephone-1.2\0'
    body = (struct.pack('>I', 1) + bytes(4) +
            struct.pack('>III', 3, len(value), 0) + value)
    body += bytes(-len(body) % 4) + struct.pack('>II', 2, 9)
    names = b'compatible\0'
    header = struct.pack('>10I', 0xd00dfeed, 56 + len(body) + len(names),
                         56, 56 + len(body), 40, 17, 16, 0, len(names), len(body))
    return header + bytes(16) + body + names


@unittest.skipUnless(uc and all(shutil.which(x) for x in
    ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy', 'llvm-objdump')),
    'optional Unicorn ARM64 execution fixture')
class HandoffCpuTests(unittest.TestCase):
    def test_image_executes_callbacks_and_preserves_transport_without_pmic_writes(self):
        self.execute_snapshot(False)

    def test_native_sequence_selects_rsb_and_assigns_address_before_reading(self):
        self.execute_snapshot(True)

    def execute_snapshot(self, native):
        with tempfile.TemporaryDirectory(prefix='handoff-cpu-fixture-', dir=ROOT / 'work') as tmp:
            out = Path(tmp) / 'build'; report = build(out, native_rsb_init=native)
            machine = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
            machine.ctl_set_cpu_model(arm.UC_CPU_ARM64_A53)
            for address, size in ((0x40080000, 0x10000), (0x4fa00000, 0x10000),
                                  (0x01c00000, 0x40000), (0x01f00000, 0x10000)):
                machine.mem_map(address, size)
            machine.mem_write(0x40080000, (out / 'Image').read_bytes())
            machine.mem_write(0x4fa00000, board_tree())
            machine.reg_write(arm.UC_ARM64_REG_X0, 0x4fa00000)
            def put(address, value): machine.mem_write(address, struct.pack('<I', value))
            def get(address): return struct.unpack('<I', machine.mem_read(address, 4))[0]
            values = {address: (address ^ 0x15555555) for address in MMIO}
            # Conditional display-bank reads must remain unavailable.
            values[CCU + 0x64] = 0
            values[0x01f01428] = 9
            values[0x01f014b0] = 8  # Only bit 3 is the A64 RSB reset.
            values[0x01f02c00] = 0x77777722
            for address, value in values.items(): put(address, value)
            put(0x01c28014, 0x20)
            rsb = 0x01f03400
            saved = {0: 0, 0x10: 0xa6, 0x1c: 0x12345678, 0x2c: 0x4e, 0x30: 0x2d0000}
            for offset, value in saved.items(): put(rsb + offset, value)
            pmic = {reg: (reg ^ 0x55) for reg in PMIC_REGS}
            serial = bytearray(); writes = []; reads = []; init_steps = []
            # Unicorn's write hook runs before the modeled store. Complete
            # an RSB read at the next instruction boundary.
            transfer = []
            def written(_, access, address, size, value, context):
                del access, context
                if 0x40080000 <= address < 0x40080000 + report['image_bytes']:
                    return  # The Image's own stack and local reader state.
                if address == 0x01c28000:
                    serial.append(value & 255)
                    if serial.endswith(b'AHV_HANDOFF_WAIT_FOR_EARLY_WDOG\n'):
                        machine.emu_stop()
                    return
                if rsb <= address < rsb + 0x34:
                    self.assertEqual(size, 4)
                    if address == rsb and value == 1:
                        self.assertTrue(native); init_steps.append('reset')
                        transfer.append(('reset', 0))
                    if address == rsb + 4:
                        self.assertTrue(native); self.assertEqual(value, 0x103)
                        init_steps.append('clock')
                    if address == rsb + 0x28:
                        self.assertTrue(native); self.assertEqual(value, 0x807c3e00)
                        init_steps.append('mode'); transfer.append(('mode', 0))
                    if address == rsb and value & 0x80:
                        command = get(rsb + 0x2c)
                        if command == 0xe8:
                            self.assertTrue(native)
                            self.assertEqual(init_steps, ['reset', 'clock', 'mode'])
                            self.assertEqual(get(rsb + 0x30), 0x2d03a3)
                            init_steps.append('address'); transfer.append(('address', 0))
                        else:
                            self.assertEqual(command, 0x8b)
                            if native:
                                self.assertEqual(init_steps, ['reset', 'clock', 'mode', 'address'])
                            reg = get(rsb + 0x10); reads.append(reg)
                            self.assertIn(reg, pmic)
                            transfer.append((value & ~0x80, pmic[reg]))
                else:
                    self.assertIn(address, (0x01c20cb0, 0x01c20cb4, 0x01c20cb8))
                writes.append(address)
            def stepped(_, address, size, context):
                del address, size, context
                if transfer:
                    control, data = transfer.pop()
                    if control == 'reset':
                        put(rsb, 0)
                    elif control == 'mode':
                        put(rsb + 0x28, 0x7c3e00); put(rsb + 0x0c, 1)
                    elif control == 'address':
                        put(rsb, 0); put(rsb + 0x0c, 1)
                    else:
                        put(rsb, control); put(rsb + 0x0c, 1); put(rsb + 0x1c, data)
            machine.hook_add(uc.UC_HOOK_MEM_WRITE, written)
            machine.hook_add(uc.UC_HOOK_CODE, stepped)
            machine.emu_start(0x40080000, 0x40090000, count=1000000)
            snapshot = parse_capture(bytes(serial), 'synthetic ARM64 CPU fixture')
            self.assertIn(b'AHV_RSB_BEGIN ready=00000001', serial)
            self.assertIn(b'AHV_RSB_STATE after_restore', serial)
            self.assertEqual(snapshot['pmic'], {f'0x{k:02x}': v for k, v in pmic.items()})
            self.assertEqual(reads, list(PMIC_REGS))
            if native:
                self.assertIn(b'AHV_RSB_NATIVE_INIT ready=00000001', serial)
                saved[0x2c] = 0xe8; saved[0x30] = 0x2d03a3
            for offset, value in saved.items(): self.assertEqual(get(rsb + offset), value)
            for address, value in values.items(): self.assertEqual(get(address), value)
            self.assertTrue(writes)
            self.assertFalse(report['hardware_executed'])
            self.assertEqual(report['native_rsb_init'], native)
            self.assertFalse(report['pmic_power_register_writes'])
