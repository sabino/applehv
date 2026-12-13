#!/usr/bin/env python3
"""Request the PinePhone's clean XNU reboot through the Omega2 UART route.

The matching diagnostic kernel must already be running, with a live UART
capture file from this boot. This sends one exact token and waits for the
guest's acknowledgement, BSD shutdown and Jumpdrive return.
"""

import argparse
import base64
from datetime import datetime, timezone
import json
from pathlib import Path
import shlex
import subprocess
import time


TOKEN = b'!AHVRB-4A102!'
READY = b'AppleHV: UART clean-reboot listener ready'
ACCEPTED = b'AppleHV: UART reboot command accepted'
MACH = b'MACH Reboot'
JUMPDRIVE = b'AppleHV starting Jumpdrive'


def active_listener_capture_length(path: Path, now: float) -> int:
    raw = path.read_bytes()
    ready_at = raw.rfind(READY)
    if (ready_at < 0 or raw.rfind(JUMPDRIVE) > ready_at or
            raw.rfind(MACH) > ready_at or raw.rfind(ACCEPTED) > ready_at):
        raise ValueError('the capture does not show an active XNU UART listener')
    if now - path.stat().st_mtime > 45:
        raise ValueError('UART capture is stale; start live capture before sending')
    return len(raw)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--uart-log', type=Path, required=True,
                        help='active append-only Omega UART capture from this boot')
    parser.add_argument('--report', type=Path, help='write a machine-readable receipt')
    parser.add_argument('--timeout', type=int, default=180)
    args = parser.parse_args()
    if not 10 <= args.timeout <= 600:
        parser.error('--timeout must be between 10 and 600 seconds')
    try:
        initial_length = active_listener_capture_length(args.uart_log, time.time())
    except ValueError as error:
        parser.error(str(error))
    remote = ('import os,termios;'
              'f=os.open("/dev/ttyS1",os.O_WRONLY|os.O_NOCTTY);'
              f'os.write(f,{TOKEN!r});termios.tcdrain(f);os.close(f)')
    encoded = base64.b64encode(remote.encode()).decode()
    command = 'python3 -c ' + shlex.quote(
        "import base64;exec(base64.b64decode('" + encoded + "'))")
    subprocess.run(['ssh', '-o', 'BatchMode=yes', 'applehv-omega2', command],
                   check=True, timeout=15, stdout=subprocess.DEVNULL)
    receipt = {'utc': datetime.now(timezone.utc).isoformat(),
               'uart_log': str(args.uart_log.resolve()),
               'token_sent': True, 'accepted': False,
               'mach_reboot': False, 'jumpdrive': False}
    start = time.monotonic()
    while time.monotonic() - start < args.timeout:
        new = args.uart_log.read_bytes()[initial_length:]
        receipt['accepted'] = ACCEPTED in new
        receipt['mach_reboot'] = MACH in new
        receipt['jumpdrive'] = JUMPDRIVE in new
        if receipt['accepted'] and receipt['mach_reboot'] and receipt['jumpdrive']:
            break
        time.sleep(.25)
    receipt['elapsed_seconds'] = round(time.monotonic() - start, 2)
    if args.report:
        args.report.write_text(json.dumps(receipt, indent=2) + '\n')
    print(json.dumps(receipt, indent=2))
    if not (receipt['accepted'] and receipt['mach_reboot'] and receipt['jumpdrive']):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
