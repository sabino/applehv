#!/usr/bin/env python3
"""Run original AArch32 MMC2 board/card reader against a synthetic QEMU eMMC."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.check_pinephone_emmc import CARD_BYTES, SECTOR, SECTOR_LBA  # noqa: E402
from scripts.check_pinephone_rtc import SYNTHETIC_DTS  # noqa: E402

COMMON = ROOT / 'platform/baremetal/pinephone-a32-irq-probe'
STORAGE = ROOT / 'platform/native/pinephone-xnu-storage'
GUEST = ROOT / 'tests'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def run(qemu: Path, out: Path, corrupt=False, timeout=15):
    qemu = qemu.resolve(strict=True)
    out = out.resolve()
    if out.exists():
        raise FileExistsError(out)
    out.mkdir(parents=True)
    inputs = [COMMON / 'start.S', COMMON / 'link.ld', COMMON / 'a32.ld',
              GUEST / 'pinephone_emmc_guest_start.S',
              GUEST / 'pinephone_emmc_guest.c',
              GUEST / 'pinephone_emmc_guest_runtime.c',
              STORAGE / 'emmc_board.h', STORAGE / 'emmc_board.c',
              STORAGE / 'emmc_transport.h', STORAGE / 'emmc_transport.c']
    report = {'schema_version': 1, 'passed': False, 'synthetic_card': True,
              'corrupt_sector': corrupt, 'physical_pinephone_executed': False,
              'qemu_sha256': digest(qemu.read_bytes()),
              'source_sha256': {str(path.relative_to(ROOT)):
                                digest(path.read_bytes()) for path in inputs},
              'commands': []}
    clang = shutil.which('clang')
    linker = shutil.which('ld.lld')
    objcopy = shutil.which('llvm-objcopy')
    dtc = shutil.which('dtc')
    if not all((clang, linker, objcopy, dtc)):
        raise RuntimeError('clang, ld.lld, llvm-objcopy and dtc are required')

    def command(argv):
        argv = [str(item) for item in argv]
        report['commands'].append(argv)
        subprocess.run(argv, cwd=out, check=True, capture_output=True)

    process = None
    try:
        dts = out / 'synthetic.dts'
        fdt = out / 'synthetic.dtb'
        dts.write_text(SYNTHETIC_DTS)
        command([dtc, '-I', 'dts', '-O', 'dtb', '-o', fdt, dts])
        common = ['-mcpu=cortex-a53', '-ffreestanding', '-fno-builtin',
                  '-fno-stack-protector', '-fno-pic', '-O2', '-Wall', '-Wextra',
                  '-Werror']
        for name, source in (
                ('entry', GUEST / 'pinephone_emmc_guest_start.S'),
                ('guest', GUEST / 'pinephone_emmc_guest.c'),
                ('runtime', GUEST / 'pinephone_emmc_guest_runtime.c'),
                ('board', STORAGE / 'emmc_board.c'),
                ('transport', STORAGE / 'emmc_transport.c')):
            command([clang, '--target=armv8a-none-eabi', '-marm',
                     '-mfloat-abi=soft', *common, '-I', STORAGE, '-c', source,
                     '-o', out / f'{name}.o'])
        command([linker, '-T', COMMON / 'a32.ld', '-o', out / 'a32.elf',
                 *(out / f'{name}.o' for name in
                   ('entry', 'guest', 'runtime', 'board', 'transport'))])
        command([objcopy, '-O', 'binary', out / 'a32.elf', out / 'a32.bin'])
        (out / 'blob.S').write_text('.section .a32_blob, "a"\n'
                                    '.incbin "a32.bin"\n')
        for name, source in (('wrapper', COMMON / 'start.S'),
                             ('blob', out / 'blob.S')):
            command([clang, '--target=aarch64-none-elf', *common,
                     '-c', source, '-o', out / f'{name}.o'])
        command([linker, '-T', COMMON / 'link.ld', '-o', out / 'probe.elf',
                 out / 'wrapper.o', out / 'blob.o'])
        command([objcopy, '-O', 'binary', out / 'probe.elf', out / 'Image'])
        report['image_sha256'] = digest((out / 'Image').read_bytes())

        card = out / 'synthetic-emmc.img'
        with card.open('xb') as stream:
            stream.truncate(CARD_BYTES)
            stream.seek(SECTOR_LBA * 512)
            data = bytearray(SECTOR)
            if corrupt:
                data[7] ^= 0xff
            stream.write(data)
        report['sector_sha256'] = digest(data)
        argv = [str(qemu), '-M',
                'applehv-pinephone-contract,virtualization=on,secure=off,gic-version=2',
                '-cpu', 'cortex-a53', '-accel', 'tcg', '-smp', '1', '-m', '128M',
                '-display', 'none', '-serial', 'null', '-serial', 'file:uart0.txt',
                '-monitor', 'none', '-nic', 'none', '-no-reboot',
                '-kernel', str(out / 'Image'), '-dtb', str(fdt),
                '-drive', f'if=sd,index=1,format=raw,readonly=on,file={card}']
        report['commands'].append(argv)
        with (out / 'stdout.txt').open('wb') as stdout, \
                (out / 'stderr.txt').open('wb') as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                serial = (out / 'uart0.txt').read_text() if \
                    (out / 'uart0.txt').exists() else ''
                if 'A32_EMMC_READ_PASS' in serial or 'A32_EMMC_FAIL_' in serial:
                    break
                if process.poll() is not None:
                    break
                time.sleep(.02)
            report['stopped_by_runner'] = process.poll() is None
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=5)
        serial = (out / 'uart0.txt').read_text() if \
            (out / 'uart0.txt').exists() else ''
        report['serial'] = serial
        report['cpu_executed'] = 'A32_EMMC_ENTER' in serial
        lines = serial.splitlines()
        report['passed'] = report['stopped_by_runner'] and (lines == [
            'A32_EMMC_ENTER', 'A32_EMMC_BOARD_READY', 'A32_EMMC_CARD_READY',
            'A32_EMMC_FAIL_DATA' if corrupt else 'A32_EMMC_READ_PASS'])
    except Exception as error:
        report['error'] = str(error)
        raise
    finally:
        if process and process.poll() is None:
            process.kill()
            process.wait()
        (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--corrupt', action='store_true')
    args = parser.parse_args()
    print(json.dumps(run(args.qemu, args.out, args.corrupt), indent=2))
