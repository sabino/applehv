#!/usr/bin/env python3
"""QTest the partial PinePhone's A64 SRAM A1 RAM window; no reset claim."""

import argparse
import json
from pathlib import Path
import tempfile

if __package__:
    from scripts.check_pinephone_framebuffer import run_qmp_case
else:
    from check_pinephone_framebuffer import run_qmp_case


SRAM_BASE = 0x00010000
SRAM_SIZE = 0x8000
JOURNAL_BASE = 0x00012000
JOURNAL_MAGIC = b"AHV1"


def require_qmp_return(result, label):
    if "error" in result or "return" not in result:
        raise RuntimeError(f"{label}: QMP failed: {result}")
    return result["return"]


def physical_bytes(root, qmp, address, length, name):
    path = root / name
    require_qmp_return(qmp("pmemsave", {"val": address, "size": length,
                                         "filename": str(path)}), name)
    data = path.read_bytes()
    if len(data) != length:
        raise RuntimeError(f"{name}: pmemsave returned {len(data)} != {length} bytes")
    return data


def exercise(root, qmp, qtest):
    # Neighboring bytes are outside the modeled SRAM region. Read-only
    # snapshots verify SRAM writes never alter either adjacent mapping.
    left_before = physical_bytes(root, qmp, SRAM_BASE - 4, 4, "left-before.bin")
    right_before = physical_bytes(root, qmp, SRAM_BASE + SRAM_SIZE, 4,
                                  "right-before.bin")
    initial = physical_bytes(root, qmp, SRAM_BASE, SRAM_SIZE, "sram-before.bin")
    qtest(f"writeb {SRAM_BASE:#x} 0xa5")
    qtest(f"writeb {SRAM_BASE + SRAM_SIZE - 1:#x} 0x5a")
    qtest(f"writel {JOURNAL_BASE:#x} 0x31564841")
    qtest(f"writel {JOURNAL_BASE + 4:#x} 0x1")
    final = physical_bytes(root, qmp, SRAM_BASE, SRAM_SIZE, "sram-after.bin")
    expected = bytearray(initial)
    expected[0] = 0xa5
    expected[-1] = 0x5a
    expected[JOURNAL_BASE - SRAM_BASE:JOURNAL_BASE - SRAM_BASE + 4] = JOURNAL_MAGIC
    expected[JOURNAL_BASE - SRAM_BASE + 4:JOURNAL_BASE - SRAM_BASE + 8] = b"\x01\x00\x00\x00"
    if final != bytes(expected):
        changed = [index for index, (before, after) in
                   enumerate(zip(expected, final)) if before != after]
        raise RuntimeError(f"SRAM contents differ at offsets {changed[:8]}")
    if physical_bytes(root, qmp, SRAM_BASE - 4, 4, "left-after.bin") != left_before:
        raise RuntimeError("mapping below SRAM changed")
    if physical_bytes(root, qmp, SRAM_BASE + SRAM_SIZE, 4,
                      "right-after.bin") != right_before:
        raise RuntimeError("mapping above SRAM changed")
    return {"phase": "sram-a1-bounds-and-journal", "base": SRAM_BASE,
            "size": SRAM_SIZE, "journal_base": JOURNAL_BASE,
            "first_last_bytes": [final[0], final[-1]],
            "journal_magic": final[JOURNAL_BASE - SRAM_BASE:
                                   JOURNAL_BASE - SRAM_BASE + 4].decode("ascii"),
            "neighbors_unchanged": True, "reset_retention_tested": False}


def check(qemu):
    with tempfile.TemporaryDirectory(prefix="ahv-pinephone-sram-") as temp:
        root = Path(temp)
        return {"passed": True, "synthetic_inputs": True, "cpu_executed": False,
                "observations": [run_qmp_case(qemu, root, "sram", 128, None,
                                               exercise)]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True)), indent=2))
