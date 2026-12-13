#!/usr/bin/env python3
"""QTest the distinct PinePhone MMC2/eMMC user-area path on a synthetic card."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.check_pinephone_rtc import SYNTHETIC_DTS  # noqa: E402


MMC0 = 0x01C0F000
MMC2 = 0x01C11000
CCU = 0x01C20000
PIO = 0x01C20800
CARD_BYTES = 3 * 1024 * 1024 * 1024
SD_BYTES = 64 * 1024 * 1024
SECTOR_LBA = 17
SECTOR = bytes((index ^ 0x5A) & 0xFF for index in range(512))
WRITE_SECTOR = bytes((index * 7 + 3) & 0xFF for index in range(512))


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def check(qemu: Path, out: Path, writable=False,
          post_identification_24mhz=False):
    qemu = qemu.resolve(strict=True)
    out = out.resolve()
    if out.exists():
        raise FileExistsError(out)
    out.mkdir(parents=True)
    report = {'schema_version': 1, 'passed': False, 'synthetic_card': True,
              'writable_test': writable,
              'post_identification_24mhz': post_identification_24mhz,
              'cpu_executed': False, 'physical_pinephone_executed': False,
              'qemu_sha256': sha256(qemu.read_bytes()), 'observations': []}
    dtc = shutil.which('dtc')
    if not dtc:
        raise RuntimeError('dtc is required')
    dts = out / 'synthetic.dts'
    fdt = out / 'synthetic.dtb'
    dts.write_text(SYNTHETIC_DTS)
    subprocess.run([dtc, '-I', 'dts', '-O', 'dtb', '-o', str(fdt), str(dts)],
                   check=True, capture_output=True)
    card = out / 'synthetic-emmc.img'
    with card.open('xb') as stream:
        stream.truncate(CARD_BYTES)
        stream.seek(SECTOR_LBA * 512)
        stream.write(SECTOR)
    report['card_bytes'] = CARD_BYTES
    report['sector_lba'] = SECTOR_LBA
    report['sector_sha256'] = sha256(SECTOR)
    sd_card = out / 'synthetic-sd.img'
    with sd_card.open('xb') as stream:
        stream.truncate(SD_BYTES)
    report['sd_card_bytes'] = SD_BYTES
    socket_dir = Path(tempfile.mkdtemp(prefix='ahv-emmc-qtest-'))
    bus_path = socket_dir / 'bus.sock'
    argv = [str(qemu), '-M',
            'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
            '-cpu', 'cortex-a53', '-accel', 'qtest', '-smp', '1', '-m', '128M',
            '-display', 'none', '-serial', 'null', '-serial', 'null',
            '-monitor', 'none', '-nic', 'none', '-dtb', str(fdt),
            '-drive', f'if=sd,index=0,format=raw,file={sd_card}',
            '-drive', f'if=sd,index=1,format=raw,readonly={"off" if writable else "on"},file={card}',
            '-qtest', f'unix:{bus_path},server=on,wait=off',
            '-qtest-log', '/dev/null']
    report['argv'] = argv
    process = None
    try:
        with (out / 'stdout.txt').open('wb') as stdout, \
                (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, stdout=stdout, stderr=stderr)
            deadline = time.monotonic() + 10
            while not bus_path.exists():
                if process.poll() is not None:
                    raise RuntimeError(f'QEMU exit {process.returncode}')
                if time.monotonic() > deadline:
                    raise TimeoutError('QTest socket did not appear')
                time.sleep(0.02)
            with socket.socket(socket.AF_UNIX) as bus:
                bus.settimeout(5)
                bus.connect(str(bus_path))
                with bus.makefile('rb') as replies:
                    def command(line):
                        bus.sendall((line + '\n').encode())
                        reply = replies.readline().decode().strip()
                        if not reply.startswith('OK'):
                            raise RuntimeError(f'{line}: {reply}')
                        return reply.split()[1:]

                    def rd(address):
                        return int(command(f'readl {address:#x}')[0], 16)

                    def wr(address, value):
                        command(f'writel {address:#x} {value:#x}')

                    def expect(name, actual, expected):
                        if actual != expected:
                            raise AssertionError(f'{name}: {actual:#x} != {expected:#x}')
                        report['observations'].append({'name': name, 'value': actual})

                    expect('mmc0-unchanged-reset', rd(MMC0), 0x300)
                    expect('mmc0-status-reset-value', rd(MMC0 + 0x3c), 0x100)
                    gated_value = rd(MMC2)
                    if gated_value == 0x300:
                        raise AssertionError('MMC2 host visible before AHB gate/reset')
                    report['observations'].append(
                        {'name': 'mmc2-bus-gated', 'value': gated_value})
                    wr(PIO + 0x48, 0x70000000)  # PC7 sentinel: not an eMMC pin.
                    for pin in (5, 6, *range(8, 17)):
                        cfg_addr = PIO + 0x48 + (pin // 8) * 4
                        shift = (pin % 8) * 4
                        wr(cfg_addr, (rd(cfg_addr) & ~(15 << shift)) | (3 << shift))
                    expect('pc7-preserved', rd(PIO + 0x48) & 0xf0000000,
                           0x70000000)
                    expect('pc16-mux', rd(PIO + 0x50) & 15, 3)
                    wr(CCU + 0x60, 1 << 10)
                    wr(CCU + 0x2c0, 1 << 10)
                    wr(CCU + 0x90, 0x8002000e)
                    expect('mmc2-gate', rd(CCU + 0x60), 1 << 10)
                    expect('mmc2-reset-released', rd(CCU + 0x2c0), 1 << 10)
                    expect('mmc2-400khz-fields', rd(CCU + 0x90), 0x8002000e)
                    expect('mmc2-host-reset', rd(MMC2), 0x300)
                    expect('mmc2-ntsr-reset', rd(MMC2 + 0x5c), 1)
                    wr(MMC2 + 0x5c, 0x80000001)
                    expect('mmc2-ntsr-mode-ignored', rd(MMC2 + 0x5c), 1)
                    wr(MMC2 + 0x5c, 0)
                    expect('mmc2-ntsr-low-bits-writable', rd(MMC2 + 0x5c), 0)
                    wr(MMC0 + 0x5c, 0x80000001)
                    expect('mmc0-ntsr-mode-preserved', rd(MMC0 + 0x5c), 0x80000001)
                    wr(MMC0 + 0x5c, 1)
                    expect('mmc2-card-present', rd(MMC2 + 0x3c) & 0x100, 0x100)
                    wr(MMC2, 7)
                    expect('mmc2-reset-self-clear', rd(MMC2) & 7, 0)
                    wr(MMC2 + 0x18, 0x80202000)
                    expect('mmc2-clock-update-clear', rd(MMC2 + 0x18) >> 31, 0)

                    def issue(number, arg=0, flags=0):
                        wr(MMC2 + 0x38, 0xffffffff)
                        wr(MMC2 + 0x1c, arg)
                        wr(MMC2 + 0x18, 0x80000000 | flags | number)
                        status = rd(MMC2 + 0x38)
                        if not status & 4 or status & 0xbfc2:
                            raise AssertionError(f'CMD{number} controller status {status:#x}')
                        return rd(MMC2 + 0x20)

                    issue(0, flags=1 << 15)
                    expect('cmd1-mmc-ocr', issue(1, 0x40ff8000, 1 << 6),
                           0xc0ff8000)
                    issue(2, flags=(1 << 6) | (1 << 7))
                    expect('cmd3-host-rca-no-error',
                           issue(3, 0x00010000, 1 << 6) & (1 << 22), 0)
                    issue(9, 0x00010000, (1 << 6) | (1 << 7))
                    expect('mmc-csd-structure', rd(MMC2 + 0x2c) >> 30, 3)
                    issue(7, 0x00010000, 1 << 6)
                    expect('cmd13-transfer', issue(13, 0x00010000, 1 << 6) &
                           0x1f00, 0x0900)
                    wr(MMC2, rd(MMC2) | 0x80000000)  # AHB FIFO mode.
                    wr(MMC2 + 0x10, 512)
                    wr(MMC2 + 0x14, 512)
                    issue(8, flags=(1 << 6) | (1 << 9) | (1 << 13))
                    ext = b''.join(rd(MMC2 + 0x200).to_bytes(4, 'little')
                                   for _ in range(128))
                    expect('ext-csd-revision', ext[192], 8)
                    expect('ext-csd-user-partition', ext[179] & 7, 0)
                    expect('ext-csd-sector-count',
                           int.from_bytes(ext[212:216], 'little'), CARD_BYTES // 512)
                    expect('ext-csd-data-over', rd(MMC2 + 0x38) & 8, 8)
                    if post_identification_24mhz:
                        def sector_read_hash():
                            wr(MMC2 + 0x14, 512)
                            issue(17, SECTOR_LBA,
                                  (1 << 6) | (1 << 9) | (1 << 13))
                            data = b''.join(
                                rd(MMC2 + 0x200).to_bytes(4, 'little')
                                for _ in range(128))
                            expect('clock-probe-data-over',
                                   rd(MMC2 + 0x38) & 8, 8)
                            return sha256(data)

                        before_clock = sector_read_hash()
                        expect('400khz-read-sha256', before_clock, sha256(SECTOR))
                        clock = rd(MMC2 + 0x04) & ~(1 << 16)
                        wr(MMC2 + 0x04, clock)
                        wr(MMC2 + 0x18, 0x80202000)
                        expect('24mhz-off-update-clear',
                               rd(MMC2 + 0x18) >> 31, 0)
                        wr(CCU + 0x90, 0x80000000)
                        expect('24mhz-oscillator-parent',
                               rd(CCU + 0x90), 0x80000000)
                        # As on A64 U-Boot, bit 7 is written; MMC2's
                        # sample-delay register need not read back in QEMU.
                        wr(MMC2 + 0x144, 0x80)
                        clock = (clock & ~255) | (1 << 16)
                        wr(MMC2 + 0x04, clock)
                        wr(MMC2 + 0x18, 0x80202000)
                        expect('24mhz-on-update-clear',
                               rd(MMC2 + 0x18) >> 31, 0)
                        expect('24mhz-one-bit-width', rd(MMC2 + 0x0c), 0)
                        after_clock = sector_read_hash()
                        expect('24mhz-read-sha256', after_clock, before_clock)
                    expect('mmc-switch-high-speed-accepted',
                           issue(6, (3 << 24) | (185 << 16) | (1 << 8),
                                 1 << 6) & (1 << 22), 0)
                    expect('mmc-boot-partition-switch-rejected',
                           issue(6, (3 << 24) | (179 << 16) | (1 << 8),
                                 1 << 6) & (1 << 22), 1 << 22)
                    wr(MMC2 + 0x14, 512)
                    issue(8, flags=(1 << 6) | (1 << 9) | (1 << 13))
                    switched_ext = b''.join(
                        rd(MMC2 + 0x200).to_bytes(4, 'little')
                        for _ in range(128))
                    expect('switched-ext-csd-timing', switched_ext[185], 1)
                    expect('switched-ext-csd-user-area', switched_ext[179] & 7, 0)
                    wr(MMC2 + 0x14, 512)
                    issue(17, SECTOR_LBA, (1 << 6) | (1 << 9) | (1 << 13))
                    data = b''.join(rd(MMC2 + 0x200).to_bytes(4, 'little')
                                    for _ in range(128))
                    if data != SECTOR:
                        raise AssertionError('CMD17 sector differs from backing image')
                    report['observations'].append({'name': 'cmd17-sector-sha256',
                                                   'value': sha256(data)})
                    expect('cmd17-data-over', rd(MMC2 + 0x38) & 8, 8)
                    wr(MMC2 + 0x14, 512)
                    write_status = issue(24, SECTOR_LBA, (1 << 6) | (1 << 9))
                    if writable:
                        expect('cmd24-writable-no-error',
                               write_status & 0xffff0000, 0)
                        for index in range(0, 512, 4):
                            wr(MMC2 + 0x200,
                               int.from_bytes(WRITE_SECTOR[index:index + 4],
                                              'little'))
                        expect('cmd24-data-over', rd(MMC2 + 0x38) & 8, 8)
                        wr(MMC2 + 0x14, 512)
                        issue(17, SECTOR_LBA, (1 << 6) | (1 << 9) | (1 << 13))
                        reread = b''.join(rd(MMC2 + 0x200).to_bytes(4, 'little')
                                          for _ in range(128))
                        if reread != WRITE_SECTOR:
                            raise AssertionError('CMD24/CMD17 readback differs')
                        report['observations'].append(
                            {'name': 'cmd24-readback-sha256',
                             'value': sha256(reread)})
                    else:
                        expect('cmd24-readonly-protected',
                               write_status & (1 << 26), 1 << 26)
                    def sd_issue(number, arg=0, response=False):
                        wr(MMC0 + 0x38, 0xffffffff)
                        wr(MMC0 + 0x1c, arg)
                        wr(MMC0 + 0x18, 0x80000000 |
                           ((1 << 6) if response else 0) | number)
                        return rd(MMC0 + 0x38), rd(MMC0 + 0x20)

                    status, _ = sd_issue(0)
                    expect('mmc0-sd-cmd0', status & 4, 4)
                    status, _ = sd_issue(55, response=True)
                    expect('mmc0-sd-cmd55', status & 4, 4)
                    status, ocr = sd_issue(41, 0x40ff8000, response=True)
                    expect('mmc0-sd-acmd41', status & 4, 4)
                    expect('mmc0-sd-ocr-voltage', ocr & 0x00ff8000,
                           0x00ff8000)
                    status, _ = sd_issue(1, 0x40ff8000, response=True)
                    expect('mmc0-rejects-mmc-cmd1', status & 2, 2)
                    expect('mmc0-still-reset', rd(MMC0), 0x300)
            process.terminate()
            process.wait(timeout=5)
        with card.open('rb') as stream:
            stream.seek(SECTOR_LBA * 512)
            if stream.read(512) != (WRITE_SECTOR if writable else SECTOR):
                raise AssertionError('backing sector changed')
        report['passed'] = True
    except Exception as error:
        report['error'] = str(error)
        raise
    finally:
        if process and process.poll() is None:
            process.kill()
            process.wait()
        bus_path.unlink(missing_ok=True)
        socket_dir.rmdir()
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--writable', action='store_true',
                        help='exercise CMD24 on a disposable synthetic eMMC image')
    parser.add_argument('--post-identification-24mhz', action='store_true',
                        help='compare CMD17 hashes at 400 kHz and 24 MHz')
    args = parser.parse_args()
    print(json.dumps(check(args.qemu, args.out, args.writable,
                           args.post_identification_24mhz), indent=2))
