import copy
import struct
import unittest

from applehv.legacy_runtime_watchdog import ARM_NOP, STORES, digest, production_timer

try:
    import unicorn as uc
    from unicorn import arm_const as arm
except ImportError:
    uc = None


def fixture(profile='m68ap'):
    kernel = bytes(6726500)
    timer = bytearray(65536)
    # Original project-owned ARM button-start block. Three stores arm WDOG0;
    # the last store publishes its already prepared mapping for reset adapters.
    words = [0xe3a00001, 0xe1a06004, 0xe58500b4, 0xe3a000b1,
             0xe58500b8, 0xe30104af, 0xe58500b0, 0xe30f0e70,
             0xe34c006d, 0xf57ff04f, 0xe5805000]
    if profile == 'n45ap':
        words[7] = 0xe30f0e18
    struct.pack_into('<11I', timer, 0xa814, *words)
    timer = bytes(timer)
    table = dict(version=1, policy='production-no-button-start-watchdog-arm',
                 profiles={profile: dict(kernel_sha256=digest(kernel),
                                        timer_sha256=digest(timer),
                                        owned_block=[0xa814, 0xa854],
                                        owned_block_sha256=digest(timer[0xa814:0xa854]))})
    return kernel, timer, table


class LegacyProductionGuardTests(unittest.TestCase):
    def test_only_original_arm_stores_change_in_each_build(self):
        for profile in ('m68ap', 'n45ap'):
            kernel, timer, table = fixture(profile)
            result, changes = production_timer(profile, kernel, timer, table=table)
            self.assertEqual([x['offset'] for x in changes], list(STORES))
            for at in range(0, len(timer), 4):
                wanted = struct.pack('<I', ARM_NOP) if at in STORES else timer[at:at+4]
                self.assertEqual(result[at:at+4], wanted)
            self.assertEqual(result[0xa83c:0xa840], timer[0xa83c:0xa840])
            with self.assertRaises(ValueError):
                production_timer(profile, kernel, result, table=table)

    def test_wrong_kernel_timer_profile_and_policy_refuse(self):
        kernel, timer, table = fixture()
        for k, t, profile in [(kernel[:-1], timer, 'm68ap'),
                              (b'x' + kernel[1:], timer, 'm68ap'),
                              (kernel, timer[:-1], 'm68ap'),
                              (kernel, timer[:-1] + b'x', 'm68ap'),
                              (kernel, timer, 'iphone313')]:
            with self.assertRaises(ValueError):
                production_timer(profile, k, t, table=table)
        wrong = copy.deepcopy(table)
        wrong['policy'] = 'trial'
        with self.assertRaises(ValueError):
            production_timer('m68ap', kernel, timer, table=wrong)

    def test_rehashed_wrong_store_or_publication_still_refuses(self):
        kernel, timer, table = fixture()
        for at in (*STORES, 0xa83c):
            bad = bytearray(timer)
            struct.pack_into('<I', bad, at, ARM_NOP)
            wrong = copy.deepcopy(table)
            binding = wrong['profiles']['m68ap']
            binding['timer_sha256'] = digest(bad)
            binding['owned_block_sha256'] = digest(bad[0xa814:0xa854])
            with self.assertRaises(ValueError):
                production_timer('m68ap', kernel, bad, table=wrong)


@unittest.skipIf(uc is None, 'optional Unicorn CPU fixture')
class LegacyProductionCpuTests(unittest.TestCase):
    def run_block(self, timer, profile):
        machine = uc.Uc(uc.UC_ARCH_ARM, uc.UC_MODE_ARM)
        code, page = 0xc06da814, 0x01c20000
        machine.mem_map(0xc06d0000, 65536)
        machine.mem_write(0xc06d0000, timer)
        machine.mem_map(page, 4096)
        initial = {0xcb0: 0x11223344, 0xcb4: 0xaabbccdc, 0xcb8: 0x55667780}
        for at, value in initial.items():
            machine.mem_write(page+at, struct.pack('<I', value))
        regs = [arm.UC_ARM_REG_R0 + i for i in range(13)]
        for i, reg in enumerate(regs):
            machine.reg_write(reg, 0x11000000+i)
        machine.reg_write(arm.UC_ARM_REG_R4, 0x22334455)
        machine.reg_write(arm.UC_ARM_REG_R5, page+0xc00)
        machine.reg_write(arm.UC_ARM_REG_SP, 0xc06df000)
        machine.reg_write(arm.UC_ARM_REG_LR, 0x778899aa)
        writes = []
        machine.hook_add(uc.UC_HOOK_MEM_WRITE,
                         lambda m, access, address, size, value, data:
                         writes.append((address, size, value)))
        machine.emu_start(code, code+44)
        words = {at: struct.unpack('<I', machine.mem_read(page+at, 4))[0]
                 for at in initial}
        pointer = 0xc06dfe70 if profile == 'm68ap' else 0xc06dfe18
        publication = struct.unpack('<I', machine.mem_read(pointer, 4))[0]
        state = [machine.reg_read(r) for r in regs + [arm.UC_ARM_REG_SP, arm.UC_ARM_REG_LR]]
        return words, publication, state, writes, initial

    def test_mapping_and_register_contract_remain_without_arm(self):
        for profile in ('m68ap', 'n45ap'):
            kernel, timer, table = fixture(profile)
            changed, _ = production_timer(profile, kernel, timer, table=table)
            original = self.run_block(timer, profile)
            disabled = self.run_block(changed, profile)
            self.assertEqual(original[0], {0xcb0: 0x14af, 0xcb4: 1, 0xcb8: 0xb1})
            self.assertEqual(disabled[0], disabled[4])
            self.assertEqual(disabled[1], 0x01c20c00)
            self.assertEqual(original[2], disabled[2])
            self.assertEqual(len(disabled[3]), 1)
            self.assertEqual(disabled[3][0][1:], (4, 0x01c20c00))


if __name__ == '__main__':
    unittest.main()
