"""Synthetic completeness and electrical decoding, never hardware acceptance."""
import unittest
from applehv.firmware_handoff import MMIO, PMIC_REGS, CCU, OPTIONAL_MMIO, decode, parse_capture, compare


class HandoffTests(unittest.TestCase):
    def frame(self):
        pmic = {reg: 0 for reg in PMIC_REGS}
        pmic.update({0x10: 0x3f, 0x12: 0xf9, 0x13: 0xec, 0x28: 11,
                     0x17: 21, 0x1b: 0, 0x20: 17, 0x35: 0x18})
        mmio = {address: 0 for address in MMIO}
        lines = ['AHV_HANDOFF_BEGIN v1', 'AHV_CPU 00000008 410fd034']
        lines += [f'AHV_MMIO {a:08x} {v:08x}' for a, v in mmio.items()]
        lines += [f'AHV_INNER {a:08x} GATED_OR_RESET' for a in OPTIONAL_MMIO]
        lines += [f'AHV_AXP {a:02x} {v:02x}' for a, v in pmic.items()]
        lines += ['AHV_HANDOFF_END pmic_errors=00000000 rsb_restore=00000001']
        return ('\n'.join(lines) + '\n').encode(), pmic, mmio

    def test_all_regulators_and_partial_camera_supply(self):
        data, pmic, mmio = self.frame(); s = parse_capture(data, 'synthetic-eMMC')
        r = s['decoded']['regulators']; self.assertEqual(len(r), 22)
        self.assertEqual((r['DLDO3']['enabled'], r['DLDO3']['programmed_millivolts']), (True, 2800))
        self.assertEqual((r['ELDO3']['enabled'], r['ELDO3']['programmed_millivolts']), (False, 700))
        self.assertEqual(r['DCDC1']['programmed_millivolts'], 3300)
        self.assertEqual(r['RTC_LDO']['programmed_millivolts'], 3000)
        self.assertEqual(s['decoded']['power']['usb_input_limit_ma'], 500)
        pmic[0x21] = 71; pmic[0x24] = 33; pmic[0x25] = 51; pmic[0x16] = 27
        r = decode(pmic, mmio)['regulators']
        self.assertEqual([r[n]['programmed_millivolts'] for n in ('DCDC2', 'DCDC5', 'DCDC6', 'DLDO2')], [1220, 1140, 1120, 3400])
        pmic[0x21] = 127; self.assertIsNone(decode(pmic, mmio)['regulators']['DCDC2']['programmed_millivolts'])

    def test_bus_reset_and_clock_polarities(self):
        _, pmic, mmio = self.frame(); mmio[CCU + 0x64] = 1 << 8
        c = decode(pmic, mmio)['clocks']['CSI']
        self.assertFalse(c['bus_gated']); self.assertTrue(c['reset_asserted'])
        mmio[CCU + 0x2c4] = 1 << 8
        self.assertFalse(decode(pmic, mmio)['clocks']['CSI']['reset_asserted'])
        # PH0/1 carry touch TWI0; PH2/3 carry the sensor TWI1 bus.
        mmio[0x01c208fc] = 0x7722
        pins = decode(pmic, mmio)['pio_muxes']
        self.assertEqual([pins[f'PH{i}'] for i in range(4)], [2, 2, 7, 7])
        self.assertIn('PH11', pins)

    def test_incomplete_error_or_duplicate_never_becomes_zero(self):
        data, _, _ = self.frame()
        for bad in (data + data, data.replace(b'AHV_AXP 28 0b\n', b''),
                    data.replace(b'AHV_AXP 28 0b', b'AHV_AXP 28 ERROR'),
                    data.replace(b'rsb_restore=00000001', b'rsb_restore=00000000'),
                    data.replace(b'AHV_AXP 28 0b', b'AHV_AXP 28 0b\nAHV_AXP 28 0b')):
            with self.assertRaises(ValueError): parse_capture(bad, 'synthetic-eMMC')

    def test_diff_preserves_raw_fields_and_capture_identity(self):
        data, _, _ = self.frame(); a = parse_capture(data, 'synthetic-SD')
        b = parse_capture(data.replace(b'AHV_AXP 12 f9', b'AHV_AXP 12 d9'), 'synthetic-eMMC')
        d = compare(a, b); self.assertEqual(len(d['changed']), 1)
        self.assertEqual(d['changed'][0]['xor'], 0x20)
        with self.assertRaises(ValueError): compare(a, a)

    def test_gated_register_is_unknown_and_wrong_cpu_or_availability_rejects(self):
        data, _, _ = self.frame(); s = parse_capture(data, 'synthetic')
        self.assertIsNone(s['mmio']['0x01000000']['value'])
        self.assertFalse(s['decoded']['clocks']['DE2_mixer0']['registers_accessible'])
        for bad in (data.replace(b'410fd034', b'410fc080'),
                    data.replace(b'AHV_INNER 01000000 GATED_OR_RESET', b'AHV_INNER 01000000 00000000')):
            with self.assertRaises(ValueError): parse_capture(bad, 'synthetic')


if __name__ == '__main__': unittest.main()
