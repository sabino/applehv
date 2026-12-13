#!/usr/bin/env python3
"""Append a one-shot BSD reboot thread call to the pinned PinePhone bundle.

Only new regular-file timer and storage images are written. The inputs and
phone are never modified. Exact hashes and a callsite check prevent reuse on
a different XNU build or module layout.
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-timed-reboot/timed_reboot.S'
EXPECTED_TIMER_SHA = '184002d76cc18f74d889e48f4a46b4d25e5eb0e63338bd8bc1797c0eda458b19'
EXPECTED_STORAGE_SHA = '6db5f833892f23aadde089a6d9d04c94092b1d401a114e702c42a52b2897ab42'
TIMER_BASE = 0xC06D0000
STORAGE_BASE = 0xC0680000
CALLSITE = 0xC068001C
OLD_TARGET = 0xC0680990
SLOT = 0xC06D8A00
LIMIT = 0xC06D9400
IRQ_UNEXPECTED_SITE = 0xC06D018C
IRQ_UNEXPECTED_OLD = bytes.fromhex('fbffffea')


def sha(blob):
    return hashlib.sha256(blob).hexdigest()


def thumb_bl(site, target):
    offset = (target & ~1) - site - 4
    if offset % 2 or not -(1 << 24) <= offset < (1 << 24):
        raise ValueError('Thumb BL target out of range')
    bits = offset & 0x1FFFFFF
    sign, i1, i2 = (bits >> 24) & 1, (bits >> 23) & 1, (bits >> 22) & 1
    j1, j2 = 1 ^ i1 ^ sign, 1 ^ i2 ^ sign
    first = 0xF000 | (sign << 10) | ((bits >> 12) & 0x3FF)
    second = 0xD000 | (j1 << 13) | (j2 << 11) | ((bits >> 1) & 0x7FF)
    return first.to_bytes(2, 'little') + second.to_bytes(2, 'little')


def arm_b(site, target):
    offset = target - site - 8
    if offset % 4 or not -(1 << 25) <= offset < (1 << 25):
        raise ValueError('ARM B target out of range')
    return (0xEA000000 | ((offset // 4) & 0xFFFFFF)).to_bytes(4, 'little')


def paired_drain_target_matches(storage_layout, restart_layout):
    """A Thumb function called through BLX must carry its state bit."""
    target = storage_layout.get('ahv_mmc_shutdown_drain')
    return target is not None and restart_layout.get(
        'ahv_mmc_shutdown_drain_target') == (target | 1)


def completion_counter_address(layout):
    """Use the exported counter; retain the pinned historical nub ABI."""
    if 'ahv_mmc_completion_counter' in layout:
        return layout['ahv_mmc_completion_counter']
    return layout['state'] + 0x76c


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-timer', type=Path, required=True)
    parser.add_argument('--source-storage', type=Path, required=True)
    parser.add_argument('--storage-elf', type=Path,
                        help='linked diagnostic storage layout for a paired hook')
    parser.add_argument('--restart-hook-elf', type=Path,
                        help='linked restart hook containing the watchdog mapping')
    parser.add_argument('--heartbeat-old-completions-va', type=lambda value: int(value, 0),
                        default=0xC06834A4,
                        help='exact old storage completion-counter VA in the source timer')
    parser.add_argument('--expected-timer-sha256',
                        help='required exact restart-hook timer hash with --storage-elf')
    parser.add_argument('--expected-storage-sha256',
                        help='required exact source storage hash with --storage-elf')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--seconds', type=int, default=720)
    parser.add_argument('--backlight-off', action='store_true',
                        help='turn PH10 backlight enable off after the logo interval')
    parser.add_argument('--backlight-seconds', type=int, default=45)
    parser.add_argument('--pmic-read', action='store_true',
                        help='read nine AXP803 registers in the headless thread call')
    parser.add_argument('--pmic-dump', action='store_true',
                        help='read AXP803 0x00-0x3f and 0x80-0x9f once in the headless thread call')
    parser.add_argument('--pmic-samples', action='store_true',
                        help='read-only AXP803 probes at early, backlight and monitor times')
    parser.add_argument('--pmic-adc', action='store_true',
                        help='also read AXP803 0x56-0x7f ADC range at each probe')
    parser.add_argument('--gpio-dump', action='store_true',
                        help='read PD/PH/PL function and data registers at the PMIC probe')
    parser.add_argument('--anx-off', action='store_true',
                        help='set only ANX7688 PD6/9/10/11 controls to defined OFF state')
    parser.add_argument('--uart-reboot', action='store_true',
                        help='poll UART0 for an explicit clean-reboot token alongside the timed fallback')
    parser.add_argument('--uart-reboot-only', action='store_true',
                        help='skip the timer after the UART listener starts; retain it if setup fails')
    parser.add_argument('--pmic-early-only', action='store_true',
                        help='PMIC probes at early and backlight times, without monitor callback')
    parser.add_argument('--pl9-input', action='store_true',
                        help='sample PL9 as GPIO input with no pull at each PMIC probe')
    parser.add_argument('--pmic-limit', action='store_true',
                        help='select the BC-detected safe AXP803 VBUS input limit early')
    parser.add_argument('--pmic-early-seconds', type=int, default=5)
    parser.add_argument('--pmic-monitor-seconds', type=int, default=600)
    args = parser.parse_args()
    if args.pmic_limit:
        args.pmic_read = True
    if args.pmic_dump:
        args.pmic_read = True
    if args.pmic_samples or args.pmic_adc or args.gpio_dump or args.pmic_early_only or args.pl9_input:
        args.pmic_read = True
    if args.pl9_input and args.anx_off:
        parser.error('--pl9-input and --anx-off are separate experiments')
    if args.pl9_input and not (args.backlight_off and args.pmic_early_only):
        parser.error('--pl9-input requires --backlight-off and --pmic-early-only')
    if args.pmic_early_only and (args.pmic_samples or args.pmic_limit):
        parser.error('--pmic-early-only cannot be combined with monitor/limit modes')
    # The ANX7688 OFF pins protect the USB-C sink path independently of the
    # display backlight.  Display trials must retain this guard with PH10 on.
    if args.pmic_dump and args.pmic_limit:
        parser.error('--pmic-dump cannot change the PMIC current limit')
    if not 30 <= args.seconds <= (86400 if args.uart_reboot else 3600):
        parser.error('--seconds must be between 30 and 3600 (86400 with --uart-reboot)')
    if args.uart_reboot and args.pmic_read:
        parser.error('--uart-reboot does not combine with PMIC probe modes')
    if args.uart_reboot_only and not args.uart_reboot:
        parser.error('--uart-reboot-only requires --uart-reboot')
    if args.backlight_off and not 30 <= args.backlight_seconds < args.seconds:
        parser.error('--backlight-seconds must be >=30 and before reboot')
    if args.pmic_read and not args.backlight_off:
        parser.error('--pmic-read requires --backlight-off')
    if (args.pmic_limit or args.pmic_samples) and not (
            1 <= args.pmic_early_seconds < args.backlight_seconds <
            args.pmic_monitor_seconds < args.seconds):
        parser.error('PMIC timing must be early < backlight < monitor < reboot')
    if args.pmic_early_only and not (
            1 <= args.pmic_early_seconds < args.backlight_seconds < args.seconds):
        parser.error('early-only PMIC timing must be early < backlight < reboot')
    out = args.out.resolve(strict=False)
    if not out.is_relative_to((ROOT / 'work').resolve()) or out.exists():
        parser.error('--out must be a new directory under work/')
    expected_timer_sha = (args.expected_timer_sha256 if
                          args.expected_timer_sha256 else EXPECTED_TIMER_SHA)
    if args.expected_timer_sha256 and not args.storage_elf:
        parser.error('--expected-timer-sha256 requires --storage-elf')
    if args.expected_timer_sha256 and not args.restart_hook_elf:
        parser.error('custom timer requires --restart-hook-elf')
    timer_source = args.source_timer.read_bytes()
    if len(timer_source) != 0x10000 or sha(timer_source) != expected_timer_sha:
        parser.error('source timer does not match the pinned physical bundle')
    storage_source = args.source_storage.read_bytes()
    expected_storage_sha = (args.expected_storage_sha256 if args.storage_elf else
                            EXPECTED_STORAGE_SHA)
    if args.storage_elf and (not expected_storage_sha or
                             len(expected_storage_sha) != 64):
        parser.error('--storage-elf requires --expected-storage-sha256')
    if not args.storage_elf and args.expected_storage_sha256:
        parser.error('--expected-storage-sha256 requires --storage-elf')
    if len(storage_source) != 0x6000 or sha(storage_source) != expected_storage_sha:
        parser.error('source storage does not match the pinned physical bundle')
    layout = {}
    if args.storage_elf:
        for line in subprocess.check_output(
                ['llvm-nm', '-an', str(args.storage_elf)], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3:
                layout[fields[2]] = int(fields[0], 16)
        required = ('ahv_mmc_nub_bootstrap', 'board_read32', 'board_write32',
                    'state', 'module_end')
        if any(name not in layout for name in required) or not (
                layout['module_end'] <= STORAGE_BASE + 0x5e80):
            parser.error('diagnostic storage ELF has an invalid layout')
    restart_layout = {}
    if args.restart_hook_elf:
        for line in subprocess.check_output(
                ['llvm-nm', '-an', str(args.restart_hook_elf)], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3:
                restart_layout[fields[2]] = int(fields[0], 16)
        if not (TIMER_BASE + 0x8200 <= restart_layout.get('ahv_watchdog_va', 0) <
                TIMER_BASE + 0x8a00):
            parser.error('restart hook has no in-slot watchdog mapping')
        if args.storage_elf and not paired_drain_target_matches(layout, restart_layout):
            parser.error('restart hook lacks the exact Thumb storage-drain target')
    displaced_target = layout.get('ahv_mmc_nub_bootstrap', OLD_TARGET)
    old = thumb_bl(CALLSITE, displaced_target)
    offset = CALLSITE - STORAGE_BASE
    if storage_source[offset:offset + 4] != old:
        parser.error('MMC bootstrap callsite does not match the pinned bundle')
    if any(timer_source[SLOT - TIMER_BASE:LIMIT - TIMER_BASE]):
        parser.error('timed-reboot code cave is not empty')
    if args.storage_elf:
        old_completion = args.heartbeat_old_completions_va.to_bytes(4, 'little')
        new_completion = completion_counter_address(layout).to_bytes(4, 'little')
        if timer_source.count(old_completion) == 1:
            timer_source = timer_source.replace(old_completion, new_completion)
        elif timer_source.count(new_completion) != 1:
            parser.error('expected heartbeat completion pointer is not unique')
    out.mkdir(parents=True)
    linker = out / 'hook.ld'
    linker.write_text(
        f'SECTIONS {{ . = 0x{SLOT:x}; .text : {{ *(.text*) *(.rodata*) *(.data*) }} '
        f'. = ALIGN(4); ahv_end = .; /DISCARD/ : {{ *(.ARM.exidx*) *(.ARM.extab*) }} }}\n'
        f'ASSERT(ahv_end <= 0x{LIMIT:x}, "timed reboot hook overflows slot")\n')
    obj = out / 'timed_reboot.o'
    elf = out / 'timed_reboot.elf'
    binary = out / 'timed_reboot.bin'
    compile_command = ['clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                    '-mthumb', '-ffreestanding', '-fno-pic']
    if args.backlight_off:
        compile_command.append('-DAHV_HEADLESS_BACKLIGHT=1')
    if args.pmic_read:
        compile_command.append('-DAHV_PMIC_PROBE=1')
    if args.pmic_dump:
        compile_command.append('-DAHV_PMIC_DUMP=1')
    if args.pmic_limit or args.pmic_samples or args.pmic_early_only:
        compile_command.append('-DAHV_PMIC_SCHEDULE=1')
    if args.pmic_early_only:
        compile_command.append('-DAHV_PMIC_EARLY_ONLY=1')
    if args.anx_off:
        compile_command.append('-DAHV_ANX_OFF=1')
    if args.uart_reboot:
        compile_command.append('-DAHV_UART_REBOOT=1')
    if args.uart_reboot_only:
        compile_command.append('-DAHV_UART_REBOOT_ONLY=1')
    if args.pl9_input:
        compile_command.append('-DAHV_PL9_INPUT=1')
    if args.pmic_adc:
        compile_command.append('-DAHV_PMIC_ADC=1')
    if args.gpio_dump:
        compile_command.append('-DAHV_GPIO_DUMP=1')
    if args.pmic_limit:
        compile_command.append('-DAHV_PMIC_LIMIT=1')
    subprocess.run(compile_command + ['-c', str(SOURCE),
                    '-o', str(obj)], check=True)
    symbols = {
        'ahv_reboot_seconds': args.seconds,
        'ahv_mmc_nub_bootstrap_target': displaced_target | 1,
        'ahv_thread_call_allocate_target': 0xC0027C0F,
        'ahv_clock_interval_to_deadline_target': 0xC0018F75,
        'ahv_thread_call_enter_delayed_target': 0xC0028445,
        'ahv_bsd_boot_target': 0xC00FD58D,
        'ahv_print_string_target': 0xC06D86E4,
        'ahv_watchdog_va_target': restart_layout.get('ahv_watchdog_va', 0xC06D8920),
    }
    if args.backlight_off or args.anx_off:
        symbols['ahv_board_read32_target'] = layout.get('board_read32', 0xC068106C) | 1
        symbols['ahv_board_write32_target'] = layout.get('board_write32', 0xC0681078) | 1
    if args.backlight_off:
        symbols['ahv_backlight_seconds'] = args.backlight_seconds
    if args.pmic_read or args.uart_reboot:
        symbols['ahv_ml_io_map_target'] = 0xC0060DDF
        symbols['ahv_pmap_map_bd_target'] = 0xC0059569
    if args.pmic_read or args.uart_reboot:
        symbols['ahv_kernel_printf_target'] = 0xC0020307
    if args.pmic_limit or args.pmic_samples or args.pmic_early_only:
        symbols['ahv_pmic_early_seconds'] = args.pmic_early_seconds
        if not args.pmic_early_only:
            symbols['ahv_pmic_monitor_seconds'] = args.pmic_monitor_seconds
    command = ['ld.lld', '-T', str(linker)]
    for key, value in symbols.items():
        command.append(f'--defsym={key}=0x{value:x}')
    subprocess.run(command + ['-o', str(elf), str(obj)], check=True)
    listed = {}
    for line in subprocess.check_output(['llvm-nm', '-n', str(elf)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3:
            listed[fields[2]] = int(fields[0], 16)
    if listed['ahv_timed_reboot_after_storage'] & ~1 != SLOT or listed['ahv_timed_reboot_end'] > LIMIT:
        raise ValueError('linked hook escapes expected slot')
    subprocess.run(['llvm-objcopy', '-O', 'binary', str(elf), str(binary)], check=True)
    hook = binary.read_bytes()
    if len(hook) > LIMIT - SLOT:
        raise ValueError('hook binary overflows slot')
    if args.uart_reboot and hook.count(b'!AHVRB-4A102!\x00') != 1:
        raise ValueError('UART reboot token missing or duplicated')
    timer = bytearray(timer_source)
    timer[SLOT - TIMER_BASE:SLOT - TIMER_BASE + len(hook)] = hook
    irq_new = None
    if args.uart_reboot:
        irq_offset = IRQ_UNEXPECTED_SITE - TIMER_BASE
        if timer[irq_offset:irq_offset + 4] != IRQ_UNEXPECTED_OLD:
            raise ValueError('unexpected-IRQ branch differs from pinned timer')
        irq_new = arm_b(IRQ_UNEXPECTED_SITE,
                        listed['ahv_uart_unexpected_irq_recover'])
        timer[irq_offset:irq_offset + 4] = irq_new
    storage = bytearray(storage_source)
    new = thumb_bl(CALLSITE, listed['ahv_timed_reboot_after_storage'])
    storage[offset:offset + 4] = new
    image = out / 'timer.bin'
    image.write_bytes(timer)
    (out / 'storage.bin').write_bytes(storage)
    report = {
        'source_timer_sha256': expected_timer_sha,
        'source_storage_sha256': expected_storage_sha,
        'storage_elf_sha256': sha(args.storage_elf.read_bytes()) if args.storage_elf else None,
        'restart_hook_elf_sha256': sha(args.restart_hook_elf.read_bytes()) if args.restart_hook_elf else None,
        'restart_hook_drain_target': (hex(restart_layout['ahv_mmc_shutdown_drain_target'])
                                      if args.storage_elf and args.restart_hook_elf else None),
        'storage_completion_counter_va': hex(completion_counter_address(layout)) if layout else None,
        'timer_sha256': sha(timer),
        'storage_sha256': sha(storage),
        'reboot_delay_seconds': args.seconds,
        'backlight_off_seconds': args.backlight_seconds if args.backlight_off else None,
        'pmic_read_seconds': args.backlight_seconds if args.pmic_read else None,
        'pmic_early_seconds': args.pmic_early_seconds if args.pmic_limit or args.pmic_samples or args.pmic_early_only else None,
        'pmic_monitor_seconds': args.pmic_monitor_seconds if args.pmic_limit or args.pmic_samples else None,
        'pmic_registers_read': (([f'0x{r:02x}' for r in (*range(0x40), *range(0x80, 0xa0))] if args.pmic_dump else ['0x03', '0x00', '0x01', '0x2c', '0x2e', '0x2f', '0x30', '0x33', '0x35'] if args.pmic_read else []) + ([f'0x{r:02x}' for r in range(0x56, 0x80)] if args.pmic_adc else [])),
        'pmic_register_writes': ['0x35[7:4]'] if args.pmic_limit else [],
        'anx_off': args.anx_off,
        'uart_reboot': args.uart_reboot,
        'uart_reboot_only': args.uart_reboot_only,
        'uart_reboot_token': '!AHVRB-4A102!' if args.uart_reboot else None,
        'uart_poll_interval_ms': 250 if args.uart_reboot else None,
        'irq_unexpected_site': hex(IRQ_UNEXPECTED_SITE) if args.uart_reboot else None,
        'irq_unexpected_old': IRQ_UNEXPECTED_OLD.hex() if args.uart_reboot else None,
        'irq_unexpected_new': irq_new.hex() if irq_new else None,
        'irq_recovery': 'mask INTID, EOI, report once from thread' if args.uart_reboot else None,
        'reboot_delay_role': ('listener-setup fallback only' if args.uart_reboot_only
                              else 'one-shot timer'),
        'gpio_registers_written': (['0x01c2087c[11:9,6]', '0x01c2086c[27:24]',
                                    '0x01c20870[15:4]'] if args.anx_off else []),
        'pl9_input': args.pl9_input,
        'r_pio_registers_written': (['0x01f02c04[7:4]=0', '0x01f02c20[3:2]=0']
                                    if args.pl9_input else []),
        'gpio_registers_read': ([f'0x{address:08x}' for address in
                                 (*range(0x01c2086c, 0x01c20880, 4),
                                  *range(0x01c208fc, 0x01c20910, 4),
                                  *range(0x01f02c00, 0x01f02c14, 4))]
                                if args.gpio_dump else []),
        'pmic_limit_policy': '1500mA on CDP/DCP, 900mA on SuperSpeed SDP, retain limit on USB2 SDP or unknown BC' if args.pmic_limit else None,
        'backlight_gpio': 'A64 PH10 (LCD-BL-EN)' if args.backlight_off else None,
        'thread_context': 'XNU delayed thread call',
        'shutdown_call': 'boot(RB_BOOT, 0, NULL)',
        'callsite_va': hex(CALLSITE), 'callsite_old': old.hex(),
        'callsite_new': new.hex(), 'code_va': hex(SLOT),
        'code_bytes': len(hook),
        'symbols': {k: hex(v) for k, v in listed.items() if k.startswith('ahv_')},
        'phone_media_written': False,
    }
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
