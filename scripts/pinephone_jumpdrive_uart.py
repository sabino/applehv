"""Run bounded Jumpdrive shell commands over the Omega2 UART route.

``--ensure-usb`` is a staging preflight: it selects USB peripheral mode only
when the Jumpdrive gadget is not attached, then waits for its host disk.
"""

import argparse
import base64
from pathlib import Path
import shlex
import subprocess
import time

UDC = "/sys/class/udc/musb-hdrc.2.auto"
HOST_EMMC = Path("/dev/disk/by-id/REPLACE_WITH_VERIFIED_EMMC")
HOST_MICROSD = Path("/dev/disk/by-id/REPLACE_WITH_VERIFIED_SD")
HOST_BLOCK_SYSFS = Path("/sys/class/block")


def host_media_present(path):
    """An empty removable LUN has a device node but no inserted media."""
    try:
        device = Path(path).resolve(strict=True)
        return int((HOST_BLOCK_SYSFS / device.name / "size").read_text()) > 0
    except (OSError, ValueError):
        return False


def run(command: str, timeout: int = 45) -> str:
    remote = r'''import os,select,termios,time,base64
fd=os.open('/dev/ttyS1',os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
a=termios.tcgetattr(fd)
a[0]=0;a[1]=0;a[2]=(a[2]&~(termios.PARENB|termios.CSTOPB|termios.CSIZE))|termios.CS8|termios.CREAD|termios.CLOCAL;a[3]=0
a[4]=termios.B115200;a[5]=termios.B115200
termios.tcsetattr(fd,termios.TCSANOW,a)
termios.tcflush(fd,termios.TCIFLUSH)
def write(data):
 while data:
  try:n=os.write(fd,data);data=data[n:]
  except BlockingIOError:time.sleep(.01)
def until(marker,timeout):
 out=bytearray();end=time.time()+timeout
 while marker not in out and time.time()<end:
  if select.select([fd],[],[],.2)[0]:
   try:b=os.read(fd,8192)
   except BlockingIOError:continue
   if b:out.extend(b)
 if marker not in out:raise RuntimeError('Jumpdrive prompt timeout: '+repr(bytes(out[-300:])))
 return bytes(out)
write(b'stty -echo\n')
until(b'# ',12)
cmd=base64.b64decode(COMMAND)
write(cmd+b'; rc=$?; echo __AHV_DONE_541__:$rc:END\n')
result=until(b':END',TIMEOUT)
os.write(1,result)
os.close(fd)
'''
    remote = remote.replace('COMMAND', repr(base64.b64encode(command.encode()).decode()))
    remote = remote.replace('TIMEOUT', str(timeout))
    encoded = base64.b64encode(remote.encode()).decode()
    ssh_command = 'python3 -c ' + shlex.quote(
        "import base64;exec(base64.b64decode('" + encoded + "'))")
    result = subprocess.run(['ssh', 'applehv-omega2', ssh_command],
                            check=True, capture_output=True, timeout=timeout + 20)
    output = result.stdout.decode('latin1', 'replace').replace('\r', '')
    if '__AHV_DONE_541__:0:END' not in output:
        raise RuntimeError(output[-1000:])
    return output


def ensure_usb_peripheral(command=run, disk_exists=None, sleep=time.sleep,
                          attempts=12, require_microsd=False):
    """Expose Jumpdrive storage before staging; never select USB host mode.

    Callers must still unmount the host's automounted partitions before any
    phone-side partition write. Returning a disk path does not authorize writes.
    """
    if disk_exists is None:
        disk_exists = lambda: (host_media_present(HOST_EMMC) and
                               (not require_microsd or host_media_present(HOST_MICROSD)))
    initial = command(f"cat {UDC}/state", 12)
    if "not attached" in initial:
        command(f"echo peripheral > {UDC}/device/mode", 12)
    elif "configured" not in initial:
        raise RuntimeError("unexpected Jumpdrive UDC state: " + initial[-200:])
    for _ in range(attempts):
        state = command(f"cat {UDC}/state", 12)
        if "configured" in state and disk_exists():
            mode = command(f"cat {UDC}/device/mode", 12).splitlines()[0]
            if mode != "b_peripheral":
                raise RuntimeError("Jumpdrive did not enter peripheral mode: " + mode)
            return {"state": "configured", "host_emmc": str(HOST_EMMC),
                    "host_microsd": str(HOST_MICROSD) if host_media_present(HOST_MICROSD) else None,
                    "mode": mode}
        sleep(1)
    raise RuntimeError("Jumpdrive USB did not configure and expose eMMC")


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", nargs="?", help="Jumpdrive shell command")
    parser.add_argument("timeout", nargs="?", type=int, default=45)
    parser.add_argument("--ensure-usb", action="store_true",
                        help="staging preflight: restore USB peripheral mode if detached")
    parser.add_argument("--require-microsd", action="store_true",
                        help="also require the recovery SD export for an SD hardware window")
    args = parser.parse_args()
    if args.ensure_usb:
        print(ensure_usb_peripheral(require_microsd=args.require_microsd))
    elif args.command:
        print(run(args.command, args.timeout))
    else:
        parser.error("provide a command or --ensure-usb")
