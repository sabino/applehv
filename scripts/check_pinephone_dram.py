#!/usr/bin/env python3
"""QTest the narrow A64 DRAM-controller handshake used by the pinned SPL."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import socket
import subprocess
import tempfile
import time

from check_pinephone_framebuffer import argv, synthetic_fdt


CCU = 0x01c20000
COM = 0x01c62000
CTL = 0x01c63000


def check(qemu):
    qemu = Path(qemu).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="ahv-pinephone-dram-") as temporary:
        root = Path(temporary)
        fdt = synthetic_fdt(root, 3072)
        bus_path = root / "qtest.sock"
        qmp_path = root / "qmp.sock"
        command = argv(qemu, fdt, 3072, None) + [
            "-qtest", f"unix:{bus_path},server=on,wait=off",
            "-qtest-log", "/dev/null",
            "-qmp", f"unix:{qmp_path},server=on,wait=off",
        ]
        with (root / "stderr.txt").open("wb") as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL,
                                       stderr=stderr)
            try:
                deadline = time.monotonic() + 10
                while not bus_path.exists() or not qmp_path.exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError(f"QTest startup: {Path(stderr.name).read_text()}")
                    time.sleep(0.01)
                with socket.socket(socket.AF_UNIX) as bus, \
                        socket.socket(socket.AF_UNIX) as monitor:
                    bus.settimeout(5)
                    monitor.settimeout(5)
                    bus.connect(str(bus_path))
                    monitor.connect(str(qmp_path))
                    with bus.makefile("rb") as replies, \
                            monitor.makefile("rb") as messages:
                        json.loads(messages.readline())

                        def qmp(command):
                            monitor.sendall((json.dumps({"execute": command}) +
                                             "\n").encode())
                            while True:
                                response = json.loads(messages.readline())
                                if "return" in response or "error" in response:
                                    if "error" in response:
                                        raise RuntimeError(f"{command}: {response}")
                                    return response["return"]

                        qmp("qmp_capabilities")
                        def request(line):
                            bus.sendall((line + "\n").encode())
                            response = replies.readline().decode().strip()
                            if not response.startswith("OK"):
                                raise RuntimeError(f"{line}: {response}")
                            return response

                        def write(address, value):
                            request(f"writel {address:#x} {value:#x}")

                        def read(address):
                            response = request(f"readl {address:#x}")
                            match = re.fullmatch(r"OK 0x([0-9a-fA-F]+)", response)
                            if not match:
                                raise RuntimeError(f"bad read response: {response}")
                            return int(match.group(1), 16)

                        def step():
                            request("clock_step 2000000")

                        def cr(page, row, bank, rank1=False):
                            page_code = page.bit_length() - 4
                            return ((0 if rank1 else 0x4f0000) | 0x1001 |
                                    page_code << 8 | (row - 1) << 4 |
                                    (bank - 2) << 2)

                        def probe(base, offset, alias):
                            write(base + 0x100, 0x13579bdf)
                            write(base + offset + 0x100, 0x2468ace0)
                            observed = (read(base + 0x100),
                                        read(base + offset + 0x100))
                            expected = ((0x2468ace0, 0x2468ace0) if alias else
                                        (0x13579bdf, 0x2468ace0))
                            if observed != expected:
                                raise RuntimeError(f"alias at {base:#x}+{offset:#x}: "
                                                   f"{observed} != {expected}")

                        if (read(CTL + 0x10), read(CTL + 0x18)) != (0, 0):
                            raise RuntimeError("PHY ready at reset")
                        write(CTL, 0x5f3)
                        step()
                        if (read(CTL + 0x10), read(CTL + 0x18)) != (0, 0):
                            raise RuntimeError("bare PIR fabricated training")

                        # Match the pinned SPL's clock/reset sequence.
                        write(CCU + 0x15c, 0x81000002)
                        write(CCU + 0x15c, 0x01000002)
                        write(CCU + 0xfc, 0)
                        write(CCU + 0x60, 0)
                        write(CCU + 0x2c0, 0)
                        write(CCU + 0x4c, 0)
                        write(CCU + 0xf4, 0)
                        write(CCU + 0x4c, 0xc0002d00)
                        step()
                        if read(CCU + 0x4c) != 0x80002d00:
                            raise RuntimeError("PLL_DDR1 update did not clear")
                        write(CCU + 0xf4, 0x00110000)
                        step()
                        if read(CCU + 0xf4) != 0x00100000:
                            raise RuntimeError("DRAM_CFG update did not clear")
                        write(CCU + 0x60, 0x4000)
                        write(CCU + 0x2c0, 0x4000)
                        write(CCU + 0xfc, 0x80000000)
                        write(CCU + 0x15c, 0x81000002)
                        write(CCU + 0xf4, 0x80100000)
                        write(CTL + 0xc, 0xc00e)
                        write(COM, 0x71001)
                        write(CTL + 0x58, 1)
                        write(CTL + 0xc0, 0x03000000)
                        write(CTL + 0x140, 3881949)
                        for lane in range(3):
                            write(CTL + 0x310 + lane * 0x80, 1)
                        write(CTL, 0x5f3)
                        step()
                        if (read(CTL + 0x10), read(CTL + 0x18)) != (0, 0):
                            raise RuntimeError("missing lane setup reported ready")
                        write(CTL + 0x310 + 3 * 0x80, 1)

                        rank0 = 0x40000000
                        rank1 = 0xc0000000
                        write(COM, cr(512, 16, 2))
                        write(COM + 4, cr(512, 16, 2, rank1=True))
                        probe(rank1, 64 * 1024 * 1024, False)

                        write(CTL, 0x5f1)
                        step()
                        if (read(CTL + 0x10), read(CTL + 0x18)) != (0, 0):
                            raise RuntimeError("unsupported PIR reported ready")
                        write(CTL, 0x5f3)
                        if (read(CTL + 0x10), read(CTL + 0x18)) != (0, 0):
                            raise RuntimeError("training completed before timer")
                        step()
                        ready = (read(CTL + 0x10), read(CTL + 0x18))
                        if ready != (1, 1):
                            raise RuntimeError(f"supported request did not finish: {ready}")
                        probe(rank0, 64 * 1024 * 1024, False)
                        probe(rank1, 64 * 1024 * 1024, True)
                        write(rank0 + 0x100, 0x13579bdf)
                        write(0x140000100, 0x2468ace0)
                        if read(rank0 + 0x100) != 0x13579bdf or \
                                read(0x140000100) == 0x2468ace0:
                            raise RuntimeError("address above A64 DRAM mirrored into RAM")
                        write(COM, cr(8192, 16, 3))
                        write(COM + 4, cr(8192, 16, 3, rank1=True))
                        probe(rank0, 4096, True)
                        probe(rank1, 4096, True)
                        write(COM, cr(4096, 16, 3))
                        write(COM + 4, cr(4096, 15, 3, rank1=True))
                        probe(rank0, 4096, False)
                        probe(rank1, 4096, False)
                        write(COM, cr(8192, 16, 3))
                        write(COM + 4, cr(8192, 16, 3, rank1=True))
                        write(CCU + 0x60, 0)
                        if (read(CTL + 0x10), read(CTL + 0x18)) != (0, 0):
                            raise RuntimeError("clock loss retained ready status")
                        probe(rank0, 4096, False)
                        probe(rank1, 4096, False)
                        write(CCU + 0x60, 0x4000)
                        write(CTL, 0x5f3)
                        qmp("system_reset")
                        step()
                        if (read(CTL + 0x10), read(CTL + 0x18)) != (0, 0):
                            raise RuntimeError("reset did not cancel pending training")
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
    return {"passed": True, "qemu_sha256": hashlib.sha256(qemu.read_bytes()).hexdigest(),
            "cpu_executed": False, "checks": ["reset-unready", "bare-pir-unready",
            "pll-and-dram-update", "unsupported-pir-unready",
            "missing-lane-unready",
            "timer-delayed-supported-pir", "clock-loss-clears-ready",
            "reset-cancels-pending-training", "3g-rank0-distinct",
            "3g-rank1-row-alias", "3g-both-page-aliases",
            "exact-geometry-distinct", "outside-dram-unmapped",
            "clock-loss-removes-alias"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", type=Path, required=True)
    print(json.dumps(check(parser.parse_args().qemu), indent=2))
