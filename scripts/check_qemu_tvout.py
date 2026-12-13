#!/usr/bin/env python3
"""Synthetic TV-out completion checks, including the CLCD regression."""
import argparse
import json
from pathlib import Path

from check_qemu_lcd import check


def tvout_checks(command, read, write, qmp):
    control, mixer, sdo = 0x39100000, 0x39200000, 0x39300000
    observed = []

    def expect(phase, status, irq):
        actual = [read(sdo + 0x280), bool(read(0x38e00008) & (1 << 30))]
        if actual != [status, irq]:
            raise RuntimeError(f'{phase}: {actual} != {[status, irq]}')
        # No mixer underflow event is invented by the completion model.
        if read(0x38e01008) & (1 << 6):
            raise RuntimeError(f'{phase}: unexpected mixer IRQ')
        observed.append({'phase': phase, 'status': status, 'irq': irq})

    expect('tvout-reset', 0, False)
    if read(sdo + 0x284) != 1 or read(control) != 2 or read(mixer) != 2:
        raise RuntimeError('TV-out reset mask/ready state')
    write(sdo + 0x284, 0)
    command('clock_step 100000000')
    expect('tvout-stopped', 0, False)
    write(sdo, 1)
    command('clock_step 100000000')
    expect('tvout-needs-mixer', 0, False)
    write(mixer, 5)
    if read(mixer) != 5:
        raise RuntimeError('Running mixer must preserve bit 2 and clear ready')
    command('clock_step 17000000')
    expect('tvout-frame', 1, True)
    write(sdo + 0x280, 0)
    write(sdo + 0x280, 2)
    expect('tvout-unrelated-ack', 1, True)
    write(sdo + 0x284, 1)
    expect('tvout-mask-retains', 1, False)
    write(sdo + 0x284, 0)
    expect('tvout-unmask-pending', 1, True)
    write(sdo + 0x280, 1)
    expect('tvout-ack', 0, False)
    write(sdo + 0x284, 1)
    command('clock_step 17000000')
    expect('tvout-frame-while-masked', 1, False)
    write(sdo + 0x280, 1)
    write(mixer, 0)
    write(sdo + 0x284, 0)
    command('clock_step 100000000')
    expect('tvout-stop-cancels-timer', 0, False)
    if read(mixer) != 2:
        raise RuntimeError('Stopped mixer not ready')
    write(mixer, 5)
    command('clock_step 17000000')
    expect('tvout-restart', 1, True)
    write(sdo, 0)
    expect('tvout-stop-preserves-latch', 1, False)
    write(sdo + 0x280, 1)
    # Byte writes must preserve adjacent register lanes.
    write(control + 0x100, 0x12345678)
    command(f'writeb {control + 0x101:#x} 0xab')
    if read(control + 0x100) != 0x1234ab78:
        raise RuntimeError('TV-out byte lane write corrupted adjacent bytes')
    write(mixer + 0x4c, 3)
    if read(mixer + 0x4c) & 2:
        raise RuntimeError('Mixer acknowledgement fabricated an underflow')
    # This RAM address used to have a firmware-specific zero-read overlay.
    write(0x08a25960, 0xdeadbeef)
    if read(0x08a25960) != 0xdeadbeef:
        raise RuntimeError('Legacy TV-out RAM overlay remains active')
    qmp('system_reset')
    expect('tvout-system-reset', 0, False)
    if read(sdo + 0x284) != 1:
        raise RuntimeError('Reset did not restore interrupt mask')
    return observed


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True), tvout_checks), indent=2))
