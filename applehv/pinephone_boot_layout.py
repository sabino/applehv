"""Reviewed physical reservations for exact-build native diagnostics.

This validates data and addresses only. It neither patches Apple code nor
uploads, runs or flashes anything. A successful plan is not a boot result.
"""
import struct

from .memory_layout import MemoryRange, validate_memory_layout
from .kernel_entry import CONTRACTS


DRAM_BASE = 0x40000000
MIN_DRAM_BYTES = 0x20000000
INITIALIZER_BASE = 0x40080000
INITIALIZER_END = 0x43000000
SCANOUT_BASE = 0x47c00000
SCANOUT_BYTES = 720 * 1440 * 4
SCANOUT_RESERVED = 0x3f5000
UBOOT_PROPER_ADDRESS = 0x4a000000
UBOOT_PROPER_RESERVED = 0x100000
UBOOT_DTB_ADDRESS = 0x4fa00000
UBOOT_STAGING_BYTES = 0x600000
KERNEL_BASE = 0x50000000
KERNEL_VIRTUAL_BASE = 0xc0000000
KERNEL_ARENA_BYTES = 0x7400000


def validate_boot_layout(bootargs, initializer_extent, loads, *, build='4A102',
                         kernel_sha256=None):
    """Check a 4 KiB boot record and all staged XNU load ranges.

    ``initializer_extent`` includes its BSS, measured from 0x40080000.
    ``loads`` contains page-rounded MemoryRange instances including names
    ``kernel``, ``device-tree`` and ``bootargs``, plus every staged adapter.
    Their contents/hashes are a separate caller responsibility.
    """
    if build not in CONTRACTS or (build != '4A102' and
            kernel_sha256 != CONTRACTS[build].kernel_sha256):
        raise ValueError('Boot layout requires its exact kernel build')
    contract = CONTRACTS[build]
    if len(bootargs) != 4096:
        raise ValueError('Expected a complete 4 KiB boot-argument page')
    words = struct.unpack_from('<14I', bootargs)
    record_version = 0x00040001 if build == '4A102' else 0x00060001
    if words[:4] != (record_version, KERNEL_VIRTUAL_BASE, KERNEL_BASE,
                     KERNEL_ARENA_BYTES):
        raise ValueError('Boot arguments differ from the reviewed ' + build + ' arena')
    if (type(initializer_extent) is not int or initializer_extent < 64 or
            INITIALIZER_BASE + initializer_extent > INITIALIZER_END):
        raise ValueError('Initializer exceeds its reserved image/heap arena')
    base, display, stride, width, height, depth = words[5:11]
    if (base, stride, width, height, depth) != (
            SCANOUT_BASE, 2880, 720, 1440, 32):
        raise ValueError('Boot video differs from the reserved physical scanout')
    if display not in (0, 1):
        raise ValueError('Unreviewed boot video display mode')
    arena = MemoryRange('xnu-arena', KERNEL_BASE, KERNEL_ARENA_BYTES)
    reserved = (
        # QEMU's generated runtime FDT currently starts at DRAM_BASE and is
        # smaller than this 512 KiB window. The initializer starts afterward.
        MemoryRange('qemu-runtime-fdt-window', DRAM_BASE,
                    INITIALIZER_BASE - DRAM_BASE),
        MemoryRange('initializer-image-and-heap', INITIALIZER_BASE,
                    INITIALIZER_END - INITIALIZER_BASE),
        MemoryRange('a32-handoff-code', 0x43000000, 0x10000),
        MemoryRange('a32-handoff-stack', 0x430f0000, 0x10000),
        MemoryRange('display-descriptor', 0x43200000, 0x1000),
        MemoryRange('physical-scanout', SCANOUT_BASE, SCANOUT_RESERVED),
        MemoryRange('qemu-fdt-window', 0x48000000, 0x10000),
        # The reviewed restored FIT loads U-Boot proper at 0x4a000000.
        # This is its low image window, not its dynamic relocation/heap.
        MemoryRange('uboot-proper-image-window', UBOOT_PROPER_ADDRESS,
                    UBOOT_PROPER_RESERVED),
        # The physical boot script loads its board DTB at 0x4fa00000;
        # leave room for U-Boot's adjacent script/image staging up to XNU.
        MemoryRange('uboot-staging-window', UBOOT_DTB_ADDRESS,
                    UBOOT_STAGING_BYTES),
        arena,
    )
    validate_memory_layout((MemoryRange('backed-dram', DRAM_BASE,
                                         MIN_DRAM_BYTES),), reserved)
    loads = tuple(loads)
    table_base = words[4]
    if table_base & 0x3fff:
        raise ValueError('Initial translation tables must be 16 KiB aligned')
    tables = MemoryRange('initial-translation-tables', table_base,
                         contract.table_bytes + 8 * 4096)
    # Exact-build entry table writes + eight 4 KiB early VM allocations are
    # observed in the existing kernel-entry analysis. Later allocation is
    # owned by XNU; this is only the initial load-overlap check.
    validate_memory_layout((arena,), (*loads, tables))
    by_name = {item.name: item for item in loads}
    if not {'kernel', 'device-tree', 'bootargs'} <= by_name.keys():
        raise ValueError('Kernel, device-tree and bootargs loads are required')
    if by_name['kernel'].start != KERNEL_BASE:
        raise ValueError('Kernel does not begin at its physical base')
    tree = by_name['device-tree']
    if (words[12] != tree.start - KERNEL_BASE + KERNEL_VIRTUAL_BASE or
            not 0 < words[13] <= tree.size):
        raise ValueError('Boot device-tree pointer/length differs from its load')
    if by_name['bootargs'].size != 4096:
        raise ValueError('Bootargs load must reserve exactly one page')
    if any(item.end > table_base for item in loads):
        raise ValueError('Staged data extends into the initial allocator frontier')
    return {
        'schema_version': 1, 'passed': True,
        'build': build,
        'physical_execution_proven': False,
        'scanout': {'base': base, 'visible_bytes': SCANOUT_BYTES,
                    'reserved_bytes': SCANOUT_RESERVED, 'width': width,
                    'height': height, 'stride': stride, 'depth': depth,
                    'display_mode': display},
        'reservations': [dict(name=r.name, start=r.start, size=r.size)
                         for r in reserved],
        'loads': [dict(name=r.name, start=r.start, size=r.size)
                  for r in loads],
        'initial_tables': dict(start=tables.start, size=tables.size),
    }
