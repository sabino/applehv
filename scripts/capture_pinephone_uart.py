#!/usr/bin/env python3
"""Capture the PinePhone UART through the configured Omega2 SSH alias."""

import argparse
import base64
import os
from pathlib import Path
import select
import shlex
import subprocess


READY = b'__AHV_UART_READY__\n'
REMOTE = r'''import os,select,termios,time
fd=os.open('/dev/ttyS1',os.O_RDONLY|os.O_NOCTTY|os.O_NONBLOCK)
a=termios.tcgetattr(fd)
a[0]=0;a[1]=0;a[2]=(a[2]&~(termios.PARENB|termios.CSTOPB|termios.CSIZE))|termios.CS8|termios.CREAD|termios.CLOCAL;a[3]=0
a[4]=termios.B115200;a[5]=termios.B115200
termios.tcsetattr(fd,termios.TCSANOW,a)
os.write(1,b'__AHV_UART_READY__\n')
end=time.monotonic()+DURATION
while time.monotonic()<end:
 if select.select([fd],[],[],0.2)[0]:
  try:data=os.read(fd,4096)
  except BlockingIOError:continue
  if data:os.write(1,data)
os.close(fd)
'''


def omega_command(duration: int) -> str:
    remote = REMOTE.replace('DURATION', str(duration))
    encoded = base64.b64encode(remote.encode()).decode()
    return 'python3 -c ' + shlex.quote(
        "import base64;exec(base64.b64decode('" + encoded + "'))")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True,
                        help='new raw UART capture file; tail -F this path')
    parser.add_argument('--duration', type=int, default=86400,
                        help='maximum capture duration in seconds (default: 24 h)')
    args = parser.parse_args()
    if not 1 <= args.duration <= 86400:
        parser.error('--duration must be between 1 and 86400 seconds')
    with args.out.open('xb') as output:
        process = subprocess.Popen(
            ['ssh', '-o', 'BatchMode=yes', 'applehv-omega2',
             omega_command(args.duration)],
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)
        try:
            if not select.select([process.stdout], [], [], 20)[0]:
                raise RuntimeError('Omega2 UART did not become ready')
            marker = process.stdout.readline()
            if marker != READY:
                raise RuntimeError('Omega2 UART startup failed: ' + repr(marker))
            print('UART_READY', args.out.resolve(), flush=True)
            while data := os.read(process.stdout.fileno(), 4096):
                output.write(data)
                output.flush()
        finally:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=10)
        if process.returncode:
            raise RuntimeError(f'Omega2 UART capture exited {process.returncode}')


if __name__ == '__main__':
    main()
