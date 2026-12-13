#!/usr/bin/env python3
"""Original synthetic MBX initialization/IRQ fixtures; no guest CPU execution."""
import argparse
import json
from pathlib import Path

from check_qemu_lcd import check


def mbx_checks(command, read, write, qmp):
    base = 0x3b000000
    observed = []

    def put(offset, value):
        write(base + offset, value)

    def expect(phase, status, irq, free=0):
        response = qmp('qom-get', {'path': '/machine/mbx', 'property': 'pool-free-pages'})
        actual = [read(base + 0x12c), bool(read(0x38e00008) & (1 << 12)), response.get('return')]
        if actual != [status, irq, free]:
            raise RuntimeError(f'{phase}: {actual} != {[status, irq, free]}')
        observed.append({'phase': phase, 'status': status, 'irq': irq, 'free_pages': free})

    expect('mbx-reset', 0, False)
    put(0x1020, 1)
    if read(base + 0x1020) != 0x10001:
        raise RuntimeError('MMU enable acknowledgement absent')
    put(0x1020, 0x10000)
    if read(base + 0x1020) != 0:
        raise RuntimeError('MMU acknowledgement remained set after disable')
    put(0x81c, 0)
    expect('context-reset-masked', 0x100, False)
    put(0x130, 0x100)
    expect('context-unmask', 0x100, True)
    put(0x12c, 0x40)
    expect('software-event-accumulates', 0x140, True)
    put(0x134, 0x100)
    expect('selective-ack', 0x40, False)
    put(0x130, 0x40)
    expect('evm-unmask-pending', 0x40, True)
    put(0x134, 0)
    expect('zero-ack', 0x40, True)
    put(0x134, 0x40)
    expect('evm-ack', 0, False)
    put(0x81c, 1)
    expect('context-reset-one', 0x100, False)
    put(0x134, 0x7ff)

    # Deliberately synthetic addresses and page range, unrelated to firmware.
    configuration = {0x1020: 1, 0x824: 0x4000, 0x828: 0xa,
                     0x82c: 0xd, 0x838: 1, 0x83c: 0x9000}
    for offset, value in configuration.items():
        put(offset, value)
    put(0x6d8, 0x09000000)
    expect('pool-initialized', 0x40, True, 4)
    put(0x134, 0x40)
    expect('pool-retained-after-ack', 0, False, 4)
    put(0x6d8, 0x09000000)
    expect('background-tag-without-init-no-event', 0, False, 4)

    invalid = [('no-mmu', 0x1020, 0), ('no-init', 0x838, 0),
               ('unaligned-table', 0x824, 0x4001),
               ('unaligned-object', 0x83c, 0x9001),
               ('reverse-range', 0x828, 0xe),
               ('outside-range', 0x82c, 8192),
               ('object-overlaps-list', 0x828, 9)]
    for phase, offset, value in invalid:
        put(0x838, 1)
        put(offset, value)
        put(0x6d8, 0x09000000)
        expect(phase, 0, False, 4)
        put(offset, configuration[offset])
    put(0x6d8, 0x12345678)
    expect('unknown-tag-no-completion', 0, False, 4)
    put(0x680, 1)
    put(0x800, 1)
    expect('unsupported-render-no-completion', 0, False, 4)
    put(0x80, 0x10)
    expect('soft-reset-clears-pool', 0, False)
    put(0x838, 1)
    put(0x6d8, 0x09000000)
    expect('reinitialize-pool', 0x40, True, 4)
    qmp('system_reset')
    expect('mbx-system-reset', 0, False)
    if read(base + 0x130) or read(base + 0x1020):
        raise RuntimeError('Reset did not clear MMU/interrupt enable')
    return observed


def fill_checks(command, read, write, qmp):
    base, ring = 0x3b000000, 0x3ba00000
    observed = []
    # Cross both a 4 KiB page and a 4 MiB GART root boundary. Physical pages
    # are deliberately noncontiguous. All bytes/coordinates are original.
    table0, table1 = 0x08010000, 0x08011000
    page0, page1 = 0x08030000, 0x08032000
    target, color = 0x003fffc0, 0x7f1234ab
    write(base + 0x1000, table0)
    write(base + 0x1004, table1)
    write(table0 + 1023 * 4, page0)
    write(table1, page1)
    write(base + 0x1020, 1)
    write(base + 0x130, 0x400)
    packet = [0xa0060500, target, 0x94060500, 0, 0x30000000,
              0x60800200, 0x8000f0f0, color, 3 << 16, (20 << 16) | 2]
    packet += [0x70000000] * 6

    def memory_reset():
        for page in (page0, page1):
            command(f'memset {page:#x} 0x1000 0xa5')

    def memory_check(painted):
        expected = bytearray(b'\xa5' * 0x2000)
        if painted:
            for y in range(2):
                for x in range(3, 20):
                    offset = 0xfc0 + y * 1280 + x * 4
                    expected[offset:offset+4] = color.to_bytes(4, 'little')
        actual = b''.join(bytes.fromhex(command(f'read {p:#x} 0x1000')[0][2:])
                          for p in (page0, page1))
        if actual != expected:
            raise RuntimeError('Fill pixels or neighboring bytes differ')

    def send(words, offset=0, submit=True):
        for index, word in enumerate(words):
            write(ring + offset + index * 4, word)
        if submit:
            write(ring, 0xf0000000)

    def expect(phase, completed):
        actual = [read(base + 0x12c), bool(read(0x38e00008) & (1 << 12))]
        expected = [0x400 if completed else 0, completed]
        if actual != expected:
            raise RuntimeError(f'{phase}: {actual} != {expected}')
        observed.append({'phase': phase, 'status': actual[0], 'irq': actual[1]})

    memory_reset()
    send(packet, submit=False)
    expect('fill-waits-for-submit', False)
    memory_check(False)
    write(ring, 0xf0000000)
    expect('fill-cross-page-and-root', True)
    memory_check(True)
    write(base + 0x134, 0x400)
    write(ring, 0xf0000000)
    expect('duplicate-submit-no-event', False)
    memory_reset()
    send(packet, offset=0x80)
    expect('fill-nonzero-ring-offset', True)
    memory_check(True)
    write(base + 0x134, 0x400)
    memory_reset()
    # A late mapping failure must leave the valid first page untouched.
    for phase, entry in [('fill-unmapped-tail', 0), ('fill-mmio-target', 0x38900000),
                         ('fill-pte-flags-unsupported', page1 | 1)]:
        write(table1, entry)
        send(packet)
        expect(phase, False)
        memory_check(False)
    write(table1, page1)
    write(base + 0x1020, 0)
    send(packet)
    expect('fill-disabled-mmu', False)
    memory_check(False)
    write(base + 0x1020, 1)
    for phase, index, value in [('fill-unknown-rop', 6, 0x8000cccc),
                                ('fill-outside-bounds', 9, (321 << 16) | 2),
                                ('fill-missing-terminator', 15, 0)]:
        changed = packet.copy(); changed[index] = value
        send(changed)
        expect(phase, False)
        memory_check(False)
    send(packet[:8])
    expect('fill-incomplete-packet', False)
    memory_check(False)
    changed = packet.copy(); changed[6] = 0x8000cccc
    send(packet + changed)
    expect('fill-bad-later-operation-atomic', False)
    memory_check(False)
    changed = packet.copy(); changed[1] += 0x1000
    send(packet + changed)
    expect('fill-bad-later-mapping-atomic', False)
    memory_check(False)
    send(packet * 17)
    expect('fill-oversize-batch-rejected', False)
    memory_check(False)
    send(packet * 16)
    expect('fill-sixteen-packet-batch', True)
    memory_check(True)
    write(base + 0x134, 0x400)
    memory_reset()
    changed = packet.copy(); changed[7] = 0xff00cc11
    send(packet + changed)
    expect('fill-batch-preserves-command-order', True)
    if read(page0 + 0xfcc) != changed[7] or read(page1 + 0x4cc) != changed[7]:
        raise RuntimeError('Later overlapping fill did not take precedence')
    qmp('system_reset')
    expect('fill-system-reset', False)
    if read(ring + 4):
        raise RuntimeError('Ring survived full reset')
    return observed


def all_checks(command, read, write, qmp):
    return (mbx_checks(command, read, write, qmp) +
            fill_checks(command, read, write, qmp) +
            legacy_2d_checks(command, read, write, qmp))


def legacy_2d_checks(command, read, write, qmp):
    """Exercise the captured 1.1.4 one-END copy/blend and mixed batch."""
    base, ring = 0x3b000000, 0x3ba00000
    table, target_pa, source_pa = 0x08012000, 0x08200000, 0x08300000
    target, source = 0x00400000, 0x00500000
    end = 0x70000000
    observations = []

    write(base + 0x1004, table)
    for page in range(150):
        write(table + page * 4, target_pa + page * 4096)
    write(table + 256 * 4, source_pa)
    write(base + 0x1020, 1)
    write(base + 0x130, 0x400)

    def send(words):
        for index, word in enumerate(words):
            write(ring + index * 4, word)
        write(ring, 0xf0000000)

    def expect(phase, success, first):
        status = read(base + 0x12c)
        irq = bool(read(0x38e00008) & (1 << 12))
        pixel = read(target_pa)
        if [status, irq, pixel] != [0x400 if success else 0, success, first]:
            raise RuntimeError(f'{phase}: status={status:#x} irq={irq} pixel={pixel:#x}')
        observations.append({'phase': phase, 'status': status, 'pixel': pixel})
        write(base + 0x134, 0x400)

    rect = (1 << 16) | 1
    copy = [0xa0060500, target, 0x94060500, source, 0x30000000,
            0x60800200, 0x8000cccc, 0xffffffff, 0, rect, end]
    blend = [0xa0060500, target, 0x94060500, source, 0x30000000,
             0x20000004, 0x095ff000, 0x60800200, 0x8002cccc,
             0xffffffff, 0, rect, end]
    fill = [0xa0060500, target, 0x94060500, 0, 0x30000000,
            0x60800200, 0x8000f0f0, 0xff000000, 0,
            (320 << 16) | 480] + [end] * 6

    command(f'memset {target_pa:#x} 0x96000 0')
    write(source_pa, 0xff112233)
    send(copy)
    expect('legacy-short-copy', True, 0xff112233)

    write(target_pa, 0)
    write(source_pa, 0x80402010)
    send(blend)
    expect('legacy-short-blend', True, 0x80402010)

    command(f'memset {target_pa:#x} 0x96000 0x77')
    write(source_pa, 0xff112233)
    send(fill + blend)
    expect('legacy-mixed-full-screen-batch', True, 0xff112233)
    if read(target_pa + 4) != 0xff000000 or \
       read(target_pa + 0x96000 - 4) != 0xff000000:
        raise RuntimeError('Mixed batch missed the full-screen fill')

    command(f'memset {target_pa:#x} 0x96000 0x77')
    write(table + 149 * 4, 0)
    send(fill + blend)
    expect('legacy-batch-unmapped-tail-atomic', False, 0x77777777)
    return observations


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True), all_checks), indent=2))
