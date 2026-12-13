"""Gate a RAM boot on every U-Boot command succeeding, without relying on exit."""
import zlib


def pinephone_production_handoff():
    """Disable only WDOG0 enable, preserve its other fields, and clear RTC routing."""
    return [
        r'setexpr.l ahv_wdog_mode *0x01c20cb8 \& 0xfffffffe',
        'mw.l 0x01c20cb8 ${ahv_wdog_mode} && itest.l *0x01c20cb8 == ${ahv_wdog_mode}',
        'mw.l 0x01f00100 0 && itest.l *0x01f00100 == 0',
    ]


def crc32_guard(address, payload, scratch=0x4f7fff00):
    if (type(address) is not int or type(scratch) is not int or
            not 0 <= address < 2**32 or not 0 <= scratch <= 2**32 - 4 or
            scratch & 3 or not payload or address + len(payload) > 2**32 or
            max(address, scratch) < min(address + len(payload), scratch + 4)):
        raise ValueError('Invalid RAM checksum region')
    # U-Boot stores the CRC as network-order bytes. itest.l reads a native
    # little-endian word on A64; compare that word, not the printed CRC.
    stored = int.from_bytes(zlib.crc32(payload).to_bytes(4, 'big'), 'little')
    return (f'crc32 {address:#x} {len(payload):#x} {scratch:#x} && '
            f'itest.l *{scratch:#x} == {stored:#x}')


def guarded_boot(commands, boot_command='booti 0x40080000 - 0x4fa00000'):
    if (not commands or any(not c or '\n' in c or '\r' in c for c in commands) or
            not boot_command.startswith('booti ') or
            any(c in boot_command for c in ('\n', '\r', ';', '&', '|'))):
        raise ValueError('Invalid guarded boot commands')
    # This board's old hush parser does not preserve a multiline && chain.
    # Gate each command separately so an earlier failure blocks all writes
    # and boot, regardless of newline handling.
    lines = ['setenv ahv_boot_guard 1']
    for index, command in enumerate(commands):
        lines += ['if test "${ahv_boot_guard}" = "1"; then',
                  f'  if {command}; then',
                  '    setenv ahv_boot_guard 1',
                  '  else', '    setenv ahv_boot_guard 0',
                  f'    echo AHV_BOOT_GUARD_FAILED step={index}',
                  '  fi', 'fi']
    lines += ['if test "${ahv_boot_guard}" = "1"; then',
              '  ' + boot_command, 'fi']
    return '\n'.join(lines) + '\n'
