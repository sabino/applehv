#!/usr/bin/env python3
"""Inject one synthetic host SETUP packet into the emulated USB device."""
import argparse
import json
from pathlib import Path

from check_qemu_lcd import check


SETUP = '8006000100001200'  # Standard GET_DESCRIPTOR(Device), length 18.


def check_setup(present):
    def run(command, read, write, qmp):
        base = 0x38400000
        memory = 0x08001000
        observations = []

        def inject(value):
            return qmp('qom-set', {'path': '/machine',
                                   'property': 'usb-host-setup', 'value': value})

        def reset_host(value=True):
            return qmp('qom-set', {'path': '/machine',
                                   'property': 'usb-host-reset', 'value': value})

        def host_in():
            return qmp('qom-get', {'path': '/machine', 'property': 'usb-host-in'})

        def host_out(value):
            return qmp('qom-set', {'path': '/machine',
                                   'property': 'usb-host-out', 'value': value})

        def rejected(phase, value):
            result = inject(value)
            if 'error' not in result:
                raise RuntimeError(f'{phase}: unexpectedly accepted: {result}')
            observations.append({'phase': phase, 'rejected': True})

        rejected('short-packet', '8006')
        rejected('non-hex-packet', '80060001000012zz')
        rejected('unarmed-endpoint', SETUP)
        if 'error' not in reset_host(False):
            raise RuntimeError('False host reset was accepted')
        write(base + 0xe00, 3)
        write(base + 0xb00, (1 << 31) | (1 << 15))
        write(base + 0x18, 1 << 12)
        write(base + 0x10, 1)  # Core reset must not impersonate a bus reset.
        if read(base + 0x14) & (1 << 12):
            raise RuntimeError('Core soft reset fabricated a USB bus reset')
        if read(base + 0xe00) != 0 or read(base + 0xb00) & (1 << 31):
            raise RuntimeError('Core soft reset retained clock gate or armed endpoint')
        observations.append({'phase': 'core-reset-register-defaults', 'passed': True})
        write(base + 0x18, 1 << 12)
        write(base + 0xe00, 3)
        if present:
            write(base + 0x804, 2)
            if 'error' not in reset_host():
                raise RuntimeError('Host reset accepted while soft disconnected')
            write(base + 0x804, 0)
            if 'error' in reset_host():
                raise RuntimeError('Connected host reset was rejected')
            if not read(base + 0x14) & (1 << 12) or \
                    not read(0x38e00008) & (1 << 19) or \
                    read(0x38e00008) & (1 << 13):
                raise RuntimeError('Host bus reset did not interrupt gated USB')
            observations.append({'phase': 'host-reset-wakes-gated-core', 'passed': True})
            write(base + 0x14, 1 << 12)
        elif 'error' not in reset_host():
            raise RuntimeError('Host reset accepted with no cable')

        write(base + 0xe00, 0)  # Clock the USB block.
        write(base + 0x18, 1 << 19)
        write(base + 0x814, 8)
        write(base + 0x81c, 1 << 16)
        write(base + 0xb10, 0x80040)
        write(base + 0xb14, memory)
        write(memory, 0)
        write(memory + 4, 0)
        write(base + 0xb00, (1 << 31) | (1 << 15))
        if not present:
            rejected('no-cable', SETUP)
            if read(memory) or read(base + 0xb08):
                raise RuntimeError('Rejected setup changed guest state')
            return observations

        write(base + 0xb14, 0)  # Unmapped DMA must fail without an interrupt.
        rejected('unmapped-dma', SETUP)
        if read(base + 0xb08):
            raise RuntimeError('Failed DMA signalled SETUP completion')
        write(base + 0xb14, base + 0x14)  # Never DMA into MMIO.
        rejected('mmio-dma', SETUP)
        if read(base + 0xb08):
            raise RuntimeError('MMIO DMA signalled SETUP completion')
        write(base + 0xb14, memory)
        result = inject(SETUP)
        if 'error' in result:
            raise RuntimeError(f'Valid setup rejected: {result}')
        actual = [read(memory), read(memory + 4), read(base + 0xb08),
                  read(base + 0x818), read(base + 0x14), read(base + 0xb00),
                  read(base + 0xb10)]
        if actual[:2] != [0x01000680, 0x00120000] or not actual[2] & 8 or \
                not actual[3] & (1 << 16) or not actual[4] & (1 << 19) or \
                actual[5] & (1 << 31) or actual[6] != 0x38 or \
                not read(0x38e00008) & (1 << 19) or \
                read(0x38e00008) & (1 << 13):
            raise RuntimeError(f'Wrong DMA/interrupt/completion: {actual}')
        observations.append({'phase': 'setup-dma-and-interrupt',
                             'guest_words': actual[:2], 'out_interrupt': actual[2],
                             'endpoint_summary': actual[3], 'global_interrupt': actual[4],
                             'remaining_transfer': actual[6]})
        rejected('endpoint-must-rearm', SETUP)
        write(base + 0xb08, 8)
        if read(base + 0xb08) & 8 or read(base + 0x14) & (1 << 19):
            raise RuntimeError('Guest interrupt acknowledge did not clear setup')
        observations.append({'phase': 'interrupt-ack', 'cleared': True})
        if 'error' not in host_in():
            raise RuntimeError('Unarmed EP0 IN token was accepted')
        descriptor = bytes.fromhex('120100020000004034127856000101020301')
        write(base + 0x18, (1 << 19) | (1 << 18))
        write(base + 0x81c, (1 << 16) | 1)
        for offset in range(0, len(descriptor), 4):
            word = descriptor[offset:offset + 4].ljust(4, b'\0')
            write(memory + 0x100 + offset, int.from_bytes(word, 'little'))
        write(base + 0x810, 1)
        write(base + 0x910, 0x80012)
        write(base + 0x914, base)  # Reject MMIO DMA with no completion.
        write(base + 0x900, (1 << 31) | (1 << 15))
        if 'error' not in host_in() or read(base + 0x908):
            raise RuntimeError('Invalid IN DMA was accepted or signalled completion')
        write(base + 0x914, memory + 0x100)
        result = host_in()
        in_state = [read(base + offset) for offset in
                    (0x908, 0x910, 0x900, 0x818)]
        irq = read(0x38e00008)
        if result.get('return') != descriptor.hex() or \
                in_state[0] != 1 or in_state[1] != 0 or \
                in_state[2] & (1 << 31) or \
                not in_state[3] & 1 or not irq & (1 << 19):
            raise RuntimeError(f'Wrong guest IN packet/completion: {result}, {in_state}, {irq:#x}')
        if 'error' not in host_in():
            raise RuntimeError('Consumed IN packet was returned twice')
        write(base + 0x908, 1)
        if read(base + 0x908) or read(base + 0x818) & 1:
            raise RuntimeError('IN transfer completion did not acknowledge')
        observations.append({'phase': 'guest-produced-in-packet',
                             'bytes': len(descriptor), 'completion_ack': True})
        if 'error' not in host_out('a') or 'error' not in host_out('gg') or \
                'error' not in host_out(''):
            raise RuntimeError('Malformed or unarmed OUT packet accepted')
        write(base + 0x814, 9)
        write(base + 0xb10, 0x80040)
        write(base + 0xb14, 0)  # A status ZLP does not access DMA memory.
        write(base + 0xb00, (1 << 31) | (1 << 15))
        if 'error' in host_out('') or read(base + 0xb08) != 1 or \
                read(base + 0xb10) != 0x40 or read(base + 0xb00) & (1 << 31):
            raise RuntimeError('Zero-length OUT status did not complete')
        if 'error' not in host_out(''):
            raise RuntimeError('OUT status packet was consumed twice')
        write(base + 0xb08, 1)
        write(memory, 0)
        write(base + 0xb10, 0x80040)
        write(base + 0xb14, memory)
        write(base + 0xb00, (1 << 31) | (1 << 15))
        if 'error' in host_out('abcd') or read(memory) & 0xffff != 0xcdab or \
                read(base + 0xb10) != 0x3e:
            raise RuntimeError('Bounded OUT data DMA or residue incorrect')
        observations.append({'phase': 'out-status-and-data', 'passed': True})
        return observations
    return run


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    qemu = args.qemu.resolve(strict=True)
    results = [check(qemu, check_setup(False)),
               check(qemu, check_setup(True), machine_options=',usb-cable=on')]
    print(json.dumps({'passed': all(r['passed'] for r in results),
                      'synthetic_inputs': True, 'cpu_executed': False,
                      'observations': [o for r in results for o in r['observations']]},
                     indent=2))
