"""Read-only PinePhone boot handoff facts; no firmware or device access.

Numeric provenance is Linux v6.12's AXP803 regulator/CCU/pinctrl tables.
The capture point is booti entry, before the native board initializer.
"""
import hashlib
import re

CCU = 0x01c20000
PIO = 0x01c20800
PRCM = 0x01f01400
RPIO = 0x01f02c00
RSB = 0x01f03400

CCU_REGS = {
    0x000: 'pll_cpux', 0x008: 'pll_audio', 0x010: 'pll_video0',
    0x018: 'pll_ve', 0x020: 'pll_ddr0', 0x028: 'pll_periph0',
    0x02c: 'pll_periph1', 0x030: 'pll_video1', 0x038: 'pll_gpu',
    0x040: 'pll_mipi', 0x044: 'pll_hsic', 0x048: 'pll_de',
    0x04c: 'pll_ddr1', 0x050: 'cpux_axi', 0x054: 'ahb1_apb1',
    0x058: 'apb2', 0x05c: 'ahb2', 0x060: 'bus_gate0',
    0x064: 'bus_gate1', 0x068: 'bus_gate2', 0x06c: 'bus_gate3',
    0x070: 'bus_gate4', 0x088: 'mmc0_clk', 0x08c: 'mmc1_clk',
    0x090: 'mmc2_clk', 0x0cc: 'usb_phy_clk', 0x0f4: 'dram_clk',
    0x0fc: 'mbus_reset', 0x100: 'dram_gate', 0x104: 'de_clk',
    0x118: 'tcon0_clk', 0x11c: 'tcon1_clk', 0x130: 'csi_misc_clk',
    0x134: 'csi_clk', 0x168: 'dsi_dphy_clk', 0x2c0: 'bus_reset0',
    0x2c4: 'bus_reset1', 0x2c8: 'bus_reset2', 0x2d0: 'bus_reset3',
    0x2d8: 'bus_reset4',
}
PORTS = {'PB': (PIO + 0x24, 10), 'PC': (PIO + 0x48, 17),
         'PD': (PIO + 0x6c, 25), 'PE': (PIO + 0x90, 18),
         'PF': (PIO + 0xb4, 6), 'PG': (PIO + 0xd8, 14),
         'PH': (PIO + 0xfc, 12),
         'PL': (RPIO, 13)}
MMIO = {CCU + off: name for off, name in CCU_REGS.items()}
MMIO.update({PRCM + 0x0c: 'r_apb0_clk', PRCM + 0x28: 'r_apb0_gate',
             PRCM + 0xb0: 'r_apb0_reset'})
for port, (base, pins) in PORTS.items():
    for n in range((pins + 7) // 8):
        MMIO[base + n * 4] = f'{port}_cfg{n}'
    for off, name in ((0x10, 'dat'), (0x14, 'drive0'), (0x18, 'drive1'),
                      (0x1c, 'pull0'), (0x20, 'pull1')):
        MMIO[base + off] = f'{port}_{name}'

# DE2 has a second level of gates/resets/dividers. Read it only if its parent
# bus is clocked and out of reset. An unavailable register remains unknown;
# no diagnostic clock/reset write is used to manufacture a readable value.
OPTIONAL_MMIO = {0x01000000 + off: (name, CCU + 0x64, CCU + 0x2c4, 1 << 12)
                 for off, name in ((0, 'de2_core_gate'), (4, 'de2_bus_gate'),
                                   (8, 'de2_reset'), (12, 'de2_divider'))}
OPTIONAL_MMIO[0x01c0c044] = ('tcon0_dclk', CCU + 0x64, CCU + 0x2c4, 1 << 3)

# Power source, regulators, charger and ADC state. No IRQ status or unknown
# register sweep. RSB reads never issue a PMIC register-write command.
PMIC_REGS = tuple(sorted({0x00, 0x01, 0x03, 0x10, 0x12, 0x13, 0x14,
    *range(0x15, 0x1e), *range(0x20, 0x26), 0x28, 0x29, 0x2a, 0x2c,
    0x30, 0x32, 0x33, 0x34, 0x35, 0x3b, *range(0x78, 0x7e),
    0x82, 0x83, 0x84, 0x90, 0x91, 0x92, 0x93, 0xb9}))

# (selector first, selector last, millivolts first, step millivolts)
REGULATORS = {}
for n in range(1, 7):
    ranges = ((0, 18, 1600, 100),) if n == 1 else (
        ((0, 70, 500, 10), (71, 75, 1220, 20)) if n in (2, 3, 4) else
        ((0, 32, 800, 10), (33, 68, 1140, 20)) if n == 5 else
        ((0, 50, 600, 10), (51, 71, 1120, 20)))
    REGULATORS[f'DCDC{n}'] = (0x1f + n, 31 if n == 1 else 127,
                              0x10, 1 << (n - 1), ranges)
for name, start, count, enable, first_bit, last, step in (
        ('ALDO', 0x28, 3, 0x13, 5, 26, 100),
        ('DLDO', 0x15, 4, 0x12, 3, 26, 100),
        ('ELDO', 0x19, 3, 0x12, 0, 24, 50),
        ('FLDO', 0x1c, 2, 0x13, 2, 15, 50)):
    for n in range(count):
        ranges = ((0, last, 700, step),)
        if name == 'DLDO' and n == 1:
            ranges += ((27, 31, 3400, 200),)
        REGULATORS[f'{name}{n + 1}'] = (start + n, 15 if name == 'FLDO' else 31,
                                      enable, 1 << (first_bit + n), ranges)
for n in (0, 1):
    REGULATORS[f'LDO_IO{n}'] = (0x91 + n * 2, 31, 0x90 + n * 2, 15,
                               ((0, 26, 700, 100),))

BLOCKS = {
    'MMC0': (0x60, 8, 0x2c0, 8), 'MMC1': (0x60, 9, 0x2c0, 9),
    'MMC2': (0x60, 10, 0x2c0, 10), 'MUSB': (0x60, 23, 0x2c0, 23),
    'EHCI0': (0x60, 24, 0x2c0, 24), 'OHCI0': (0x60, 28, 0x2c0, 28),
    'EHCI1': (0x60, 25, 0x2c0, 25), 'OHCI1': (0x60, 29, 0x2c0, 29),
    'CSI': (0x64, 8, 0x2c4, 8), 'DE2': (0x64, 12, 0x2c4, 12),
    'TCON0': (0x64, 3, 0x2c4, 3), 'TCON1': (0x64, 4, 0x2c4, 4),
    'DSI': (0x60, 1, 0x2c0, 1), 'TWI0': (0x6c, 0, 0x2d8, 0),
    'TWI1': (0x6c, 1, 0x2d8, 1), 'TWI2': (0x6c, 2, 0x2d8, 2),
}


def decode(pmic, mmio):
    regulators = {}
    for name, (reg, mask, en_reg, en_mask, ranges) in REGULATORS.items():
        selector = pmic[reg] & mask
        mv = next((mv + (selector - lo) * step
                   for lo, hi, mv, step in ranges if lo <= selector <= hi), None)
        enabled = (pmic[en_reg] & en_mask) == 3 if name.startswith('LDO_IO') else \
            bool(pmic[en_reg] & en_mask)
        regulators[name] = dict(enabled=enabled, selector=selector,
                                programmed_millivolts=mv, voltage_valid=mv is not None)
    regulators['DC1SW'] = dict(enabled=bool(pmic[0x12] & 128),
        programmed_millivolts=regulators['DCDC1']['programmed_millivolts'],
        parent='DCDC1', voltage_valid=regulators['DCDC1']['voltage_valid'])
    regulators['RTC_LDO'] = dict(enabled='fixed-not-switchable-in-source-table',
        programmed_millivolts=3000, measured=False, voltage_valid=True)
    clocks = {name: dict(bus_gated=not bool(mmio[CCU + gate] & (1 << gb)),
                        reset_asserted=not bool(mmio[CCU + reset] & (1 << rb)))
              for name, (gate, gb, reset, rb) in BLOCKS.items()}
    usb = mmio[CCU + 0xcc]
    for n in (0, 1):
        clocks[f'USB_PHY{n}'] = dict(clock_gated=not bool(usb & (1 << (8 + n))),
                                    reset_asserted=not bool(usb & (1 << n)))
    clocks['CSI']['mclk_gated'] = not bool(mmio[CCU + 0x134] & (1 << 15))
    clocks['CSI']['sclk_gated'] = not bool(mmio[CCU + 0x134] & (1 << 31))
    for n, name in enumerate(('mixer0', 'mixer1', 'writeback', 'rotation')):
        values = [mmio.get(0x01000000 + off) for off in (0, 4, 8, 12)]
        clocks['DE2_' + name] = dict(registers_accessible=all(v is not None for v in values))
        if all(v is not None for v in values):
            clocks['DE2_' + name].update(core_gated=not bool(values[0] & (1 << n)),
                bus_gated=not bool(values[1] & (1 << n)),
                reset_asserted=not bool(values[2] & (1 << n)),
                divisor=((values[3] >> (n * 4)) & 15) + 1)
    for n in (0, 1, 2):
        v = mmio[CCU + 0x88 + n * 4]
        clocks[f'MMC{n}'].update(module_gated=not bool(v & (1 << 31)),
            parent_selector=(v >> 24) & 3, m_divisor=(v & 15) + 1,
            n_divisor=1 << ((v >> 16) & 3))
    muxes = {f'{port}{pin}': (mmio[base + (pin // 8) * 4] >> ((pin % 8) * 4)) & 15
             for port, (base, pins) in PORTS.items() for pin in range(pins)}
    limit = pmic[0x35] >> 4
    power = dict(input_status=f'0x{pmic[0]:02x}', mode_status=f'0x{pmic[1]:02x}',
        vbus_present=bool(pmic[0] & 0x20), vbus_in_use=bool(pmic[0] & 0x10),
        battery_present=bool(pmic[1] & 0x20), charging=bool(pmic[0] & 4),
        charger_enabled=bool(pmic[0x33] & 128), bc_enabled=bool(pmic[0x2c] & 1),
        usb_input_limit_ma=(100, 500, 900)[limit] if limit < 3 else
                           limit * 500 if limit < 8 else 4000,
        charger_control1=f'0x{pmic[0x33]:02x}', charger_control2=f'0x{pmic[0x34]:02x}',
        usb_input_control=f'0x{pmic[0x30]:02x}', limit_control=f'0x{pmic[0x35]:02x}')
    return dict(regulators=regulators, clocks=clocks, pio_muxes=muxes, power=power)


def parse_capture(data, loader):
    if not isinstance(data, bytes) or not loader:
        raise ValueError('Require UART bytes and explicit loader identity')
    text = data.decode('ascii', errors='replace').replace('\r', '')
    begin = 'AHV_HANDOFF_BEGIN v1'
    end = 'AHV_HANDOFF_END pmic_errors=00000000 rsb_restore=00000001'
    if text.count(begin) != 1 or text.count(end) != 1:
        raise ValueError('Missing, incomplete or repeated handoff snapshot')
    frame = text.split(begin)[1].split(end)[0]
    pmic, mmio = {}, {}
    for line in frame.splitlines():
        match = re.fullmatch(r'AHV_MMIO ([0-9a-f]{8}) ([0-9a-f]{8})', line)
        if match:
            addr, value = (int(x, 16) for x in match.groups())
            if addr not in MMIO or addr in mmio:
                raise ValueError('Unexpected or duplicate MMIO entry')
            mmio[addr] = value
        match = re.fullmatch(r'AHV_INNER ([0-9a-f]{8}) ([0-9a-f]{8}|GATED_OR_RESET)', line)
        if match:
            addr = int(match[1], 16)
            if addr not in OPTIONAL_MMIO or addr in mmio:
                raise ValueError('Unexpected or duplicate inner clock entry')
            mmio[addr] = None if match[2] == 'GATED_OR_RESET' else int(match[2], 16)
        match = re.fullmatch(r'AHV_AXP ([0-9a-f]{2}) ([0-9a-f]{2})', line)
        if match:
            addr, value = (int(x, 16) for x in match.groups())
            if addr not in PMIC_REGS or addr in pmic:
                raise ValueError('Unexpected or duplicate PMIC entry')
            pmic[addr] = value
        if line.startswith(('AHV_MMIO ', 'AHV_AXP ', 'AHV_INNER ')) and not re.fullmatch(
                r'AHV_MMIO [0-9a-f]{8} [0-9a-f]{8}|AHV_AXP [0-9a-f]{2} [0-9a-f]{2}|'
                r'AHV_INNER [0-9a-f]{8} ([0-9a-f]{8}|GATED_OR_RESET)', line):
            raise ValueError('Invalid hardware value; errors cannot stand in for zero')
    if set(pmic) != set(PMIC_REGS) or set(mmio) != set(MMIO) | set(OPTIONAL_MMIO):
        raise ValueError('Snapshot coverage incomplete')
    cpu = re.findall(r'^AHV_CPU ([0-9a-f]{8}) ([0-9a-f]{8})$', frame, re.M)
    if len(cpu) != 1 or int(cpu[0][0], 16) not in (4, 8) or (int(cpu[0][1], 16) >> 4) & 0xfff != 0xd03:
        raise ValueError('Snapshot requires one Cortex-A53 nonsecure entry')
    for addr, (_, gate, reset, mask) in OPTIONAL_MMIO.items():
        readable = bool(mmio[gate] & mask and mmio[reset] & mask)
        if readable != (mmio[addr] is not None):
            raise ValueError('Inner clock availability contradicts parent state')
    return dict(schema_version=1, loader=loader,
        capture_point='booti-entry-before-native-initializer',
        uart_sha256=hashlib.sha256(data).hexdigest(),
        pmic={f'0x{k:02x}': v for k, v in pmic.items()},
        mmio={f'0x{k:08x}': dict(name=MMIO[k] if k in MMIO else OPTIONAL_MMIO[k][0], value=v)
              for k, v in mmio.items()},
        decoded=decode(pmic, mmio),
        limits=['Voltage values are programmed selectors, not a voltmeter measurement.',
                'RTC LDO is a fixed 3 V source-table fact, not a register measurement.',
                'Battery/source/ADC state can vary between captures.',
                'No driver adoption or normalization has been executed.'])


def compare(a, b):
    if a['capture_point'] != b['capture_point'] or a['loader'] == b['loader']:
        raise ValueError('Compare different loaders at the same capture point')
    if set(a['mmio']) != set(b['mmio']) or set(a['pmic']) != set(b['pmic']):
        raise ValueError('Comparison coverage differs')
    changed = []
    for group in ('pmic', 'mmio'):
        for key, before in a[group].items():
            after = b[group][key]
            x, y = (before, after) if group == 'pmic' else (before['value'], after['value'])
            if x != y:
                changed.append(dict(group=group, address=key, before=x, after=y,
                    xor=x ^ y if x is not None and y is not None else None,
                    name=before.get('name') if group == 'mmio' else None))
    return dict(schema_version=1, capture_point=a['capture_point'],
                before_loader=a['loader'], after_loader=b['loader'],
                before_uart_sha256=a['uart_sha256'], after_uart_sha256=b['uart_sha256'],
                changed=changed, decoded_before=a['decoded'], decoded_after=b['decoded'])


def emit_plan_header():
    lines = ['/* Original read-only capture plan; generated from firmware_handoff.py. */',
             'static const uint32_t snapshot_mmio[] = {']
    lines += [f'  0x{addr:08x}u, /* {name} */' for addr, name in MMIO.items()]
    lines += ['};', 'typedef struct { uint32_t address, gate, reset, mask; } SnapshotInner;',
              'static const SnapshotInner snapshot_inner[] = {']
    lines += [f'  {{0x{addr:08x}u, 0x{gate:08x}u, 0x{reset:08x}u, 0x{mask:x}u}}, /* {name} */'
              for addr, (name, gate, reset, mask) in OPTIONAL_MMIO.items()]
    lines += ['};', 'static const uint8_t snapshot_axp[] = {']
    lines += [f'  0x{reg:02x}u,' for reg in PMIC_REGS]
    return '\n'.join(lines + ['};', ''])
