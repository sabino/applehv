# 84. PinePhone memory-attribute readout and write-back trial

The 29 September readout-only phone boot reached the original
`IOMobileFramebufferUserClient`, displayed and blanked the lock screen, and
returned to Jumpdrive through clean UART reboot. The full post-run data copy
had its HFS clean bit set, passed `fsck_hfs -dfn` with exit 0, and retained
root SHA-256
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The phone reports `SCTLR=00d0382d`: TRE is **clear**, so AArch32 legacy
TEX/C/B page descriptors apply. It reads inherited
`PRRR=440c0400/NMRR=000000ff`, but those fields have no effect with TRE
clear. The apparent PRRR/cache benchmark contradiction came from applying
the remap-register decode when the processor was using legacy descriptors.

| Phone VA | Descriptor / PAR | Applied type | 8 x 64 KiB copy |
| --- | --- | --- | --- |
| Heap `e20d9000` | L2 `5311801e`, PAR `5311827c` | Normal, inner/outer WB | 24,278 CNTPCT ticks |
| Graphics kernel `eeaae000` | L2 `58000016`, PAR `580002b0` | Device, shareable | 675,909 ticks |
| Diagnostic `c7e00000` | L1 `58000412`, PAR `58000290` | Strongly-ordered | Not benchmarked |
| RTC `eeaa5000` | L2 `01f00012`, PAR `01f00290` | Strongly-ordered MMIO | Not benchmarked |

The SpringBoard user graphics alias was observed in QEMU's TTBR0, not
directly through phone PAR: `0x58000837` was its original C0/B1 PTE.
QEMU has `SCTLR=10d0382d` (TRE **set**) and `PRRR=NMRR=0`. It has no
physical cache timing model, so its copy ticks cannot decide the phone
performance question. The NuttX MAIR value remains visible through the
phone's AArch32 PRRR/NMRR readout, and would matter only if TRE were set.
No PRRR/NMRR programming is part of this trial.

The old `c7e00000` section maps the first 1 MiB of the 12 MiB graphics
pool. The early UART/panel diagnostic installed it. Removing it at the first
serial callback made QEMU fault during console startup, so the cache trial
retires the exact section at display startup after the console handoff.
QEMU then reports a translation fault for `c7e00000` and retains the RTC
Device mapping. Arm requires aliases of one physical range to agree on
memory type and, for Normal memory, cacheability/shareability
([Armv8-A memory model, section 13](https://developer.arm.com/-/media/Arm%20Developer%20Community/PDF/Learn%20the%20Architecture/Armv8-A%20memory%20model%20guide.pdf?revision=58b1dd0a-3800-4218-b21a-f95a0332034c)).

The pinned cache-trial hook changes only `pmap_enter` mappings whose
physical page falls in `0x58000000..0x58bfffff`: it clears the private
WIMG IO bit and leaves all other mappings untouched. The first-presentation
QEMU RAM audit found 3,072 kernel graphics PTEs `...01e` and 150
SpringBoard user PTEs `...83f`. Every mapped pool page was C1/B1, no
mixed pool alias or index-1 pool PTE remained, and the diagnostic section
was absent. The user L2 table at `0x51e3a000` is referenced by the L1
entry at `0x511400bc`. No user device PA mapping or MMIO at index 3/7
appeared in this snapshot. Later user pages pass through the same
physical-range hook. QEMU reached the original framebuffer client and the
blank state without panic in the gate run. QEMU's variable userland timing
also produced two boots without the blank marker; those runs were not
treated as performance evidence.

The 29 September write-back phone trial measured `SCTLR=00d0382d`
again. Its graphics-kernel descriptor changed to `5800001e` with PAR
`5800027c`, the same Normal WB type as the heap. The retired
`c7e00000` alias faults on translation. The physical-range `pmap_enter`
hook covered 3,072 kernel mappings and 150 user mappings; the first
presentation table audit found no remaining mixed graphics-pool aliases.
The 8 x 64 KiB benchmark fell from 675,909 to 23,533 counter ticks,
matching the 24,184-tick heap result. In the first 20 four-frame samples,
median surface read time fell from 8.43 to 2.76 ms and median copy time
from 16.50 to 11.01 ms. Median present gap moved only from 93.12 to
90.36 ms; the two early post-client 20-second heartbeats still spent
about 0.2–0.3% of time in WFI. SpringBoard's CPU work and timer timing,
not the display copy, now dominate the animation. The user reported a
visible but incomplete improvement.

The full 12-minute run showed no panic, queue-full, or failed-request
line. A UART-requested clean reboot invoked WDOG0 and returned to
Jumpdrive. The post-run data volume retained HFS clean bit
`0x80000100`, passed full host `fsck_hfs -dfn` with exit 0, and root
SHA-256 stayed `a2a4776d…01e17c`. Battery was 34% before and 36%
afterward while charging over USB. The WB change is kept and the
display performance track is closed. For future DE2 zero-copy, a WB
surface will require cleaning to PoC before each flip. The exact
measurement and hashes are in
[`pinephone-graphics-pool-wb-2026-09-29.json`](../validation/pinephone-graphics-pool-wb-2026-09-29.json).

The original A64 RTC adapter now requests an explicit Device remap for its
4 KiB MMIO page before reading the calendar. Its private XNU binding must
be rebuilt together with both calendar/gettime callback pointers; changing
the adapter ABI while retaining the old private callsite causes a QEMU
panic. The tracked adapter's C tests and freestanding Thumb cross-build
passed. `scripts/check_pinephone_rtc_link.py` now checks the linked shim
bytes, exact pinned-kernel SHA-256, and the gettime Thumb callsite against
the linked symbol. The private linked build invokes it for both QEMU and
phone kernels and records the results. QEMU and phone execution of the
corrected private binding are recorded separately; a cross-build alone is
not that evidence.

Arm's *ARM1176JZF-S Technical Reference Manual*, table 3-99 and the CP15
reset table, gives PRRR=`0x00098aa4` and NMRR=`0x44e048e0` as the ARM1176
reset values. They were not programmed: phone TRE=0 makes them irrelevant
to this result. The Cortex-A53 TRM lists ATS1CPR and the 64-bit PAR
register used for the probe. Private QEMU snapshots, phone UART
captures, exact build hashes, and the full data-volume copies live under ignored
`work/native-display-perf-20260929-001/`.
