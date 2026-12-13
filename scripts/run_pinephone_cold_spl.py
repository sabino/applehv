#!/usr/bin/env python3
"""Run an A64 SPL source image against the PinePhone QEMU model and eMMC image.

QEMU injects the SPL into SRAM at the post-ROM entry. This is a repeatable
SPL/DRAM/eMMC diagnostic, not evidence that the A64 BootROM read the card.
An optional byte models the boot-media field written by the BootROM in SRAM;
the source SPL remains unchanged. The card is attached with QEMU snapshot COW,
and this runner refuses block devices.
"""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import stat
import subprocess
import sys
import tempfile
import time


SPL_LOAD = 0x10000
SPL_ENTRY = 0x10060
SPL_BYTES = 32768
EMMC_SPL_OFFSET = 0x20000
EMMC_FIT_OFFSET = 0x28000
SAMPLE_BYTES = 1024 * 1024


def regular(path):
    path = Path(path).resolve(strict=True)
    if not stat.S_ISREG(path.stat().st_mode):
        raise ValueError(f"Expected a regular file, not a device: {path}")
    return path


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def emmc_sample(path):
    info = path.stat()
    with path.open("rb") as stream:
        head = stream.read(SAMPLE_BYTES)
        stream.seek(EMMC_SPL_OFFSET)
        embedded = stream.read(SPL_BYTES)
        stream.seek(EMMC_FIT_OFFSET)
        fit_header = stream.read(8)
    return {
        "bytes": info.st_size,
        "mtime_ns": info.st_mtime_ns,
        "first_mib_sha256": hashlib.sha256(head).hexdigest(),
        "embedded_spl_offset": EMMC_SPL_OFFSET,
        "embedded_spl_egon": embedded[4:12] == b"eGON.BT0",
        "embedded_spl_sha256": hashlib.sha256(embedded).hexdigest(),
        "fit_offset": EMMC_FIT_OFFSET,
        "fit_fdt_magic": fit_header[:4] == b"\xd0\x0d\xfe\xed",
        "fit_fdt_total_size": int.from_bytes(fit_header[4:], "big"),
    }


def check_inputs(qemu, spl, dtb, emmc):
    qemu, spl, dtb, emmc = map(regular, (qemu, spl, dtb, emmc))
    if not os.access(qemu, os.X_OK):
        raise ValueError(f"QEMU is not executable: {qemu}")
    data = spl.read_bytes()
    if len(data) != SPL_BYTES or data[4:12] != b"eGON.BT0":
        raise ValueError("Expected an unchanged 32 KiB eGON SPL")
    dtb_header = dtb.read_bytes()[:8]
    if (len(dtb_header) != 8 or dtb_header[:4] != b"\xd0\x0d\xfe\xed" or
            int.from_bytes(dtb_header[4:], "big") != dtb.stat().st_size):
        raise ValueError("Board DTB header/size is invalid")
    if emmc.stat().st_size < EMMC_SPL_OFFSET + SPL_BYTES:
        raise ValueError("eMMC image is too small to contain its SPL window")
    return qemu, spl, dtb, emmc


def capture_cpu(qmp_path):
    """Pause a still-running guest and retain its exact CPU register snapshot."""
    with socket.socket(socket.AF_UNIX) as monitor:
        monitor.settimeout(3)
        monitor.connect(str(qmp_path))
        with monitor.makefile("rb") as replies:
            json.loads(replies.readline())

            def qmp(name, arguments=None):
                command = {"execute": name}
                if arguments is not None:
                    command["arguments"] = arguments
                monitor.sendall((json.dumps(command) + "\n").encode())
                while True:
                    response = json.loads(replies.readline())
                    if "error" in response:
                        raise RuntimeError(f"{name}: {response['error']}")
                    if "return" in response:
                        return response["return"]

            qmp("qmp_capabilities")
            qmp("stop")
            registers = qmp("human-monitor-command",
                            {"command-line": "info registers"})
            status = qmp("query-status")
            qmp("quit")
            return registers, status


def run(qemu, spl, dtb, emmc, out, seconds=8, boot_media=None):
    if not 0 < seconds <= 300:
        raise ValueError("Observation seconds must be between 0 and 300")
    if boot_media is not None and not 0 <= boot_media <= 255:
        raise ValueError("BootROM media byte must fit in one byte")
    qemu, spl, dtb, emmc = check_inputs(qemu, spl, dtb, emmc)
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    # The workspace path can exceed Linux's 108-byte UNIX socket limit.
    qmp_dir = tempfile.TemporaryDirectory(prefix="ahv-cold-qmp-")
    qmp_path = Path(qmp_dir.name) / "qmp.sock"
    before = emmc_sample(emmc)
    data = bytearray(spl.read_bytes())
    source_spl_sha256 = hashlib.sha256(data).hexdigest()
    handoff_spl = out / "spl-postrom.bin"
    if boot_media is not None:
        # This is the SRAM header byte populated by the A64 BootROM, not an
        # edit to the image's on-disk SPL or to the eMMC backing file.
        data[0x28] = boot_media
    # Always load the private copy whose content was hashed. QEMU must not
    # reopen an input SPL that could change after we recorded its digest.
    handoff_spl.write_bytes(data)
    handoff_spl_sha256 = sha256(handoff_spl)
    argv = [
        str(qemu), "-M",
        "applehv-pinephone-contract,virtualization=off,secure=on,gic-version=2",
        "-cpu", "cortex-a53", "-accel", "tcg", "-smp", "1", "-m", "3G",
        "-display", "none", "-monitor", "none", "-nic", "none",
        "-qmp", f"unix:{qmp_path},server=on,wait=off",
        "-serial", "null", "-serial", "file:uart0.txt",
        "-D", "qemu.log", "-d", "guest_errors,unimp",
        "-dtb", str(dtb),
        "-drive", "if=sd,index=1,format=raw,snapshot=on,cache=writethrough,file=" + str(emmc),
        "-device", f"loader,file={handoff_spl},addr={SPL_LOAD:#x},force-raw=on",
        "-device", f"loader,addr={SPL_ENTRY:#x},cpu-num=0", "-no-reboot",
    ]
    report = {
        "schema_version": 1,
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "entry_method": "QEMU loader injected SPL into SRAM; BootROM not executed",
        "bootrom_media_byte_at_sram_header_0x28": boot_media,
        "emmc_snapshot_cow": True,
        "qemu_sha256": sha256(qemu),
        "source_spl_sha256": source_spl_sha256,
        "injected_spl_sha256": handoff_spl_sha256,
        "dtb_sha256": sha256(dtb),
        "emmc_before": before,
        "source_spl_matches_emmc_spl": before["embedded_spl_sha256"] == source_spl_sha256,
        "injected_spl_matches_emmc_spl": before["embedded_spl_sha256"] == handoff_spl_sha256,
        "observation_seconds": seconds,
        "command": argv,
    }
    process = None
    started = time.monotonic()
    try:
        with (out / "stdout.txt").open("wb") as stdout, \
                (out / "stderr.txt").open("wb") as stderr:
            process = subprocess.Popen(argv, cwd=out, stdout=stdout, stderr=stderr)
            try:
                process.wait(timeout=seconds)
                report["stopped_by_runner"] = False
            except subprocess.TimeoutExpired:
                report["stopped_by_runner"] = True
                try:
                    registers, status = capture_cpu(qmp_path)
                    (out / "cpu-registers.txt").write_text(registers)
                    report["qmp_status_at_stop"] = status
                    report["cpu_registers_sha256"] = hashlib.sha256(
                        registers.encode()).hexdigest()
                    pc = re.search(r"\bPC=([0-9a-fA-F]+)", registers)
                    report["cpu_pc_at_stop"] = ("0x" + pc.group(1).lower()
                                                if pc else None)
                except (OSError, ValueError, RuntimeError) as error:
                    report["qmp_capture_error"] = str(error)
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
        report["elapsed_seconds"] = round(time.monotonic() - started, 3)
        report["qemu_returncode"] = process.returncode
        stderr_text = (out / "stderr.txt").read_text(errors="replace")
        report["qemu_stderr_tail"] = stderr_text[-2048:]
        uart = (out / "uart0.txt").read_bytes() if (out / "uart0.txt").exists() else b""
        log = (out / "qemu.log").read_text(errors="replace") if \
            (out / "qemu.log").exists() else ""
        report["uart_bytes"] = len(uart)
        report["uart_sha256"] = hashlib.sha256(uart).hexdigest()
        report["uboot_banner_seen"] = b"U-Boot " in uart
        report["darwin_banner_seen"] = b"Darwin Kernel Version" in uart
        report["invalid_accesses"] = re.findall(
            r"Invalid (?:read|write) at addr 0x[0-9a-fA-F]+[^\n]*", log)[:20]
    finally:
        if process is not None and process.poll() is None:
            process.kill()
            process.wait()
        try:
            after = emmc_sample(emmc)
            report["emmc_after"] = after
            report["emmc_sample_unchanged"] = before == after
            (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
        finally:
            qmp_dir.cleanup()
    if not report["emmc_sample_unchanged"]:
        raise RuntimeError("eMMC image size, mtime, or sampled contents changed")
    if report["qemu_returncode"] != 0:
        raise RuntimeError("QEMU failed; see stderr.txt and report.json")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", required=True, type=Path)
    parser.add_argument("--spl", required=True, type=Path)
    parser.add_argument("--dtb", required=True, type=Path)
    parser.add_argument("--emmc", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--seconds", type=float, default=8)
    parser.add_argument("--boot-media", type=lambda value: int(value, 0),
                        help="BootROM-written SPL SRAM header byte, e.g. 0x12 for MMC2 high")
    args = parser.parse_args()
    result = run(args.qemu, args.spl, args.dtb, args.emmc, args.out,
                 args.seconds, args.boot_media)
    print(json.dumps({key: value for key, value in result.items()
                      if key not in ("command", "emmc_before", "emmc_after")},
                     indent=2))
    sys.exit(0)
