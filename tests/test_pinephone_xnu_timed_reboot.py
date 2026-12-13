"""The PMIC timer build changes only a checked callsite and empty code slot."""

import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

from scripts import build_pinephone_xnu_timed_reboot as builder


@unittest.skipUnless(all(shutil.which(tool) for tool in
                         ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy')),
                     'AArch32 cross-build tools unavailable')
class TimedRebootBuildTests(unittest.TestCase):
    def test_completion_counter_survives_storage_layout_changes(self):
        layout = {'state': 0xC0683000,
                  'ahv_mmc_completion_counter': 0xC0684200}
        self.assertEqual(builder.completion_counter_address(layout), 0xC0684200)
        self.assertEqual(builder.completion_counter_address(
            {'ahv_mmc_completion_counter': 0xC0684200}), 0xC0684200)
        self.assertEqual(builder.completion_counter_address({'state': 0xC0683000}),
                         0xC068376C)

    def test_paired_drain_requires_thumb_state_bit(self):
        storage = {'ahv_mmc_shutdown_drain': 0xC06802C0}
        self.assertFalse(builder.paired_drain_target_matches(
            storage, {'ahv_mmc_shutdown_drain_target': 0xC06802C0}))
        self.assertTrue(builder.paired_drain_target_matches(
            storage, {'ahv_mmc_shutdown_drain_target': 0xC06802C1}))

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=builder.ROOT / 'work')
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.timer = self.base / 'timer-source.bin'
        self.storage = self.base / 'storage-source.bin'
        timer = bytearray(0x10000)
        site = builder.IRQ_UNEXPECTED_SITE - builder.TIMER_BASE
        timer[site:site + 4] = builder.IRQ_UNEXPECTED_OLD
        self.timer.write_bytes(timer)
        storage = bytearray(0x6000)
        storage[builder.CALLSITE-builder.STORAGE_BASE:
                builder.CALLSITE-builder.STORAGE_BASE+4] = builder.thumb_bl(
                    builder.CALLSITE, builder.OLD_TARGET)
        self.storage.write_bytes(storage)
        self.timer_sha = hashlib.sha256(self.timer.read_bytes()).hexdigest()
        self.storage_sha = hashlib.sha256(storage).hexdigest()

    def run_builder(self, *extra):
        out = self.base / 'output'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '720',
                '--backlight-off', '--pmic-limit', *extra]
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        return out

    def test_pmic_build_preserves_pinned_inputs_and_all_other_bytes(self):
        out = self.run_builder()
        report = json.loads((out / 'report.json').read_text())
        new_timer = (out / 'timer.bin').read_bytes()
        new_storage = (out / 'storage.bin').read_bytes()
        slot = builder.SLOT-builder.TIMER_BASE
        self.assertEqual(report['pmic_register_writes'], ['0x35[7:4]'])
        self.assertLessEqual(report['code_bytes'], builder.LIMIT-builder.SLOT)
        self.assertEqual(new_timer[:slot], self.timer.read_bytes()[:slot])
        self.assertEqual(new_timer[slot+report['code_bytes']:],
                         self.timer.read_bytes()[slot+report['code_bytes']:])
        call = builder.CALLSITE-builder.STORAGE_BASE
        self.assertEqual(new_storage[:call], self.storage.read_bytes()[:call])
        self.assertEqual(new_storage[call+4:], self.storage.read_bytes()[call+4:])
        self.assertEqual(hashlib.sha256(self.timer.read_bytes()).hexdigest(),
                         self.timer_sha)
        self.assertEqual(hashlib.sha256(self.storage.read_bytes()).hexdigest(),
                         self.storage_sha)
        self.assertIn(b'fallback 900mA readback OK', new_timer)

    def test_rejects_monitor_after_reboot(self):
        with self.assertRaises(SystemExit):
            self.run_builder('--pmic-monitor-seconds', '720')
        self.assertFalse((self.base / 'output').exists())

    def test_read_only_full_pmic_dump_fits_slot(self):
        out = self.base / 'dump'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '120',
                '--backlight-off', '--pmic-dump']
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        report = json.loads((out / 'report.json').read_text())
        self.assertEqual(len(report['pmic_registers_read']), 96)
        self.assertEqual(report['pmic_register_writes'], [])
        self.assertLess(report['code_bytes'], builder.LIMIT-builder.SLOT)

    def test_read_only_timed_adc_samples_fit_slot(self):
        out = self.base / 'samples'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '90',
                '--backlight-off', '--backlight-seconds', '30',
                '--pmic-samples', '--pmic-adc', '--pmic-monitor-seconds', '60']
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        report = json.loads((out / 'report.json').read_text())
        self.assertEqual(report['pmic_early_seconds'], 5)
        self.assertEqual(report['pmic_monitor_seconds'], 60)
        self.assertEqual(report['pmic_register_writes'], [])
        self.assertIn('0x7d', report['pmic_registers_read'])
        self.assertLess(report['code_bytes'], builder.LIMIT-builder.SLOT)

    def test_gpio_snapshot_is_read_only_and_fits_slot(self):
        out = self.base / 'gpio'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '90',
                '--backlight-off', '--backlight-seconds', '30', '--gpio-dump']
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        report = json.loads((out / 'report.json').read_text())
        self.assertEqual(len(report['gpio_registers_read']), 15)
        self.assertIn('0x01f02c10', report['gpio_registers_read'])
        self.assertEqual(report['pmic_register_writes'], [])
        self.assertIn(b'AppleHV GPIO: addr=', (out / 'timer.bin').read_bytes())
        self.assertLess(report['code_bytes'], builder.LIMIT-builder.SLOT)

    def test_anx_off_probe_has_only_four_gpio_controls_and_two_pmic_times(self):
        out = self.base / 'anx-off'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '90',
                '--backlight-off', '--backlight-seconds', '45',
                '--pmic-early-only', '--pmic-early-seconds', '5', '--anx-off']
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        report = json.loads((out / 'report.json').read_text())
        self.assertTrue(report['anx_off'])
        self.assertEqual(report['pmic_early_seconds'], 5)
        self.assertEqual(report['pmic_read_seconds'], 45)
        self.assertIsNone(report['pmic_monitor_seconds'])
        self.assertEqual(report['pmic_register_writes'], [])
        self.assertEqual(report['gpio_registers_written'], [
            '0x01c2087c[11:9,6]', '0x01c2086c[27:24]',
            '0x01c20870[15:4]'])
        self.assertIn(b'defined OFF pins verified', (out / 'timer.bin').read_bytes())
        self.assertLess(report['code_bytes'], builder.LIMIT-builder.SLOT)

    def test_anx_off_keeps_display_backlight_on(self):
        out = self.base / 'lit-panel'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '180',
                '--anx-off']
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        report = json.loads((out / 'report.json').read_text())
        timer = (out / 'timer.bin').read_bytes()
        self.assertTrue(report['anx_off'])
        self.assertIsNone(report['backlight_off_seconds'])
        self.assertIn(b'defined OFF pins verified', timer)
        self.assertNotIn(b'headless backlight off PH10', timer)
        self.assertEqual(report['gpio_registers_written'], [
            '0x01c2087c[11:9,6]', '0x01c2086c[27:24]',
            '0x01c20870[15:4]'])

    def test_uart_reboot_listener_fits_slot_and_receiver_fifo(self):
        out = self.base / 'uart'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '3600',
                '--anx-off', '--uart-reboot', '--uart-reboot-only']
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        report = json.loads((out / 'report.json').read_text())
        token = report['uart_reboot_token'].encode()
        self.assertLessEqual(len(token), 16)
        self.assertEqual((out / 'timer.bin').read_bytes().count(token + b'\x00'), 1)
        self.assertTrue(report['uart_reboot_only'])
        self.assertEqual(report['reboot_delay_role'], 'listener-setup fallback only')
        site = builder.IRQ_UNEXPECTED_SITE - builder.TIMER_BASE
        self.assertEqual((out / 'timer.bin').read_bytes()[site:site + 4],
                         builder.arm_b(builder.IRQ_UNEXPECTED_SITE,
                                       int(report['symbols']['ahv_uart_unexpected_irq_recover'], 16)))
        self.assertLess(report['code_bytes'], builder.LIMIT-builder.SLOT)

    def test_pl9_probe_only_selects_input_without_pull(self):
        out = self.base / 'pl9-input'
        argv = ['build_pinephone_xnu_timed_reboot.py',
                '--source-timer', str(self.timer), '--source-storage',
                str(self.storage), '--out', str(out), '--seconds', '90',
                '--backlight-off', '--backlight-seconds', '45',
                '--pmic-early-only', '--pmic-early-seconds', '5', '--pl9-input']
        with patch.object(sys, 'argv', argv), \
                patch.object(builder, 'EXPECTED_TIMER_SHA', self.timer_sha), \
                patch.object(builder, 'EXPECTED_STORAGE_SHA', self.storage_sha):
            builder.main()
        report = json.loads((out / 'report.json').read_text())
        self.assertFalse(report['anx_off'])
        self.assertTrue(report['pl9_input'])
        self.assertEqual(report['gpio_registers_written'], [])
        self.assertEqual(report['r_pio_registers_written'], [
            '0x01f02c04[7:4]=0', '0x01f02c20[3:2]=0'])
        self.assertEqual(report['pmic_register_writes'], [])
        self.assertIn(b'AppleHV PL9: input=', (out / 'timer.bin').read_bytes())


if __name__ == '__main__':
    unittest.main()
