"""Failing shell commands must never reach boot, including unavailable CRC32."""
import subprocess
import unittest
from applehv.uboot_guard import crc32_guard, guarded_boot, pinephone_production_handoff


class UbootGuardTests(unittest.TestCase):
    ENV_STUB = 'setenv() { printf -v "$1" "%s" "${2-}"; }\n'

    def test_production_handoff_preserves_other_watchdog_fields_and_clears_routing(self):
        stub = r'''
setexpr.l() {
    test "$2" = '*0x01c20cb8' && test "$3" = '&' && test "$4" = 0xfffffffe || return 1
    printf -v "$1" '%x' "$((MODE & 0xfffffffe))"
}
mw.l() {
    case "$1" in
    0x01c20cb8) MODE=$((16#$2));;
    0x01f00100) RTC=$((16#$2));;
    *) return 1;;
    esac
}
itest.l() {
    case "$1" in
    '*0x01c20cb8') test "$MODE" = "$((16#$3))";;
    '*0x01f00100') test "$RTC" = "$((16#$3))";;
    *) return 1;;
    esac
}
booti() { echo BOOT_EXECUTED; echo "$MODE $CFG $RTC"; }
'''
        for mode in (0, 0xb1, 0xffffffff, 0x82345670):
            with self.subTest(mode=mode):
                script = (f'MODE={mode}; CFG=3735928559; RTC=1521242789\n' +
                          self.ENV_STUB + stub + guarded_boot(pinephone_production_handoff()))
                result = subprocess.run(['bash'], input=script, capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn('BOOT_EXECUTED', result.stdout)
                self.assertIn(f'{mode & 0xfffffffe} 3735928559 0', result.stdout)
        script = (self.ENV_STUB + 'booti() { echo BOOT_EXECUTED; }\n' +
                  guarded_boot(pinephone_production_handoff()))
        result = subprocess.run(['bash'], input=script, capture_output=True, text=True)
        self.assertNotIn('BOOT_EXECUTED', result.stdout)
        self.assertIn('AHV_BOOT_GUARD_FAILED', result.stdout)

    def test_failure_at_each_stage_stops_mutation_and_boot(self):
        for failed in ('load', 'crc32', 'preimage', 'write', 'postimage', ''):
            with self.subTest(failed=failed):
                prologue = ('step() { echo "$1"; test "$1" != "$FAILED"; }\n'
                            'booti() { echo BOOT_EXECUTED; }\n')
                commands = ['step ' + name for name in
                            ('load', 'crc32', 'preimage', 'write', 'postimage')]
                guarded = guarded_boot(commands)
                self.assertNotIn('&&\n', guarded)
                script = ('FAILED=' + repr(failed) + '\n' + self.ENV_STUB +
                          prologue + guarded)
                p = subprocess.run(['bash'], input=script, capture_output=True, text=True)
                self.assertEqual(p.returncode, 0, p.stderr)
                self.assertEqual('BOOT_EXECUTED' in p.stdout, not failed)
                if failed == 'preimage':
                    self.assertNotIn('write', p.stdout)

    def test_unavailable_checksum_command_cannot_boot(self):
        script = (self.ENV_STUB + 'booti() { echo BOOT_EXECUTED; }\n' +
                  guarded_boot(['true', crc32_guard(0x50000000, b'fixture'), 'true']))
        p = subprocess.run(['bash'], input=script, capture_output=True, text=True)
        self.assertNotIn('BOOT_EXECUTED', p.stdout)
        self.assertIn('AHV_BOOT_GUARD_FAILED', p.stdout)
        self.assertIn('crc32', p.stderr)

    def test_crc_operand_matches_network_bytes_in_little_endian_ram(self):
        self.assertEqual(crc32_guard(0x50000000, b'123456789'),
                         'crc32 0x50000000 0x9 0x4f7fff00 && '
                         'itest.l *0x4f7fff00 == 0x2639f4cb')

    def test_clear_bootargs_accepts_absent_and_rejects_failed_deletion(self):
        for value, deletion_fails in (('', True), ('stale', False), ('stale', True)):
            with self.subTest(value=value, deletion_fails=deletion_fails):
                prologue = (self.ENV_STUB + f'bootargs={value!r}\n' +
                            'setenv() { if test "$1" = bootargs; then ' +
                            ('false' if deletion_fails else 'bootargs=') +
                            '; else printf -v "$1" "%s" "${2-}"; fi; }\n' +
                            'booti() { echo BOOT_EXECUTED; }\n')
                script = prologue + guarded_boot([
                    'test -z "${bootargs}" || setenv bootargs',
                    'test -z "${bootargs}"'])
                result = subprocess.run(['bash'], input=script,
                                        capture_output=True, text=True)
                self.assertEqual('BOOT_EXECUTED' in result.stdout,
                                 not value or not deletion_fails, result.stderr)

    def test_checksum_scratch_must_not_overlap_payload(self):
        for address in (0x50000000, 0x50000003):
            with self.subTest(address=address), self.assertRaises(ValueError):
                crc32_guard(address, b'fixture', 0x50000000)
