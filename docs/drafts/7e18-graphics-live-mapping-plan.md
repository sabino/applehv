# 7E18 live graphics mapping observation plan

7 October 2026. Read-only design study against original kernel SHA-256
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
No diagnostic was implemented here; no source, frozen timing receipt, Apple
text, mapping, clock, or active phone trial was changed.

A small original binding diagnostic can identify the kernel VA, PA and
attributes of a source the adapter actually consumed. Two ATS/PAR samples
cannot establish the producer mapping or all aliases. One bounded full
page-table census could establish a consistent table snapshot after the
conditions below are proved. That implementation is not ready from the
current evidence, and a snapshot alone does not justify a future cache hook.

## Observe the existing presentation, without creating another mapping

The shared service validates the BGRA 320×480 surface, stride and descriptor
length before calling `descriptor_read_bytes` for each row. For 7E18 it gets
the descriptor through the IOSurface vtable slot `0x78`, with device NULL.
The binding caches that descriptor and its normal `descriptor.map(0)` result.
`IOMemoryDescriptor::map` at `0xc019214c` explicitly calls its mapping path
with `kernel_task`; `IOMemoryMap::getVirtualAddress` at `0xc0191494` returns
the current CPU VA. Therefore `active_mapping` does not identify the task
that rendered the image. Naming it a SpringBoard mapping would be unjustified.

The smallest useful observation point is the first `off==0` read after the
normal mapping already succeeded, with a completion record emitted only
after the whole frame and stock swap completion succeed. Carry the surface,
descriptor and mapping identities, default/non-default classification,
validated length/stride, first-read timestamp and completed presentation
number. A rejected or interrupted copy is not a presented-source receipt.
The service's actual default-surface field is `self+0x18c`; use the existing
exact-build layout, not a pointer/PA guess. Capture the first completed
default and first completed non-default source independently. The first two
frames can share one descriptor and must not be mistaken for two surfaces.

An initial kernel-only record may contain first/last source VA and PAR,
TTBR0/TTBR1, TTBCR, SCTLR, PRRR/NMRR and the raw relevant descriptors.
Label that explicitly as two kernel translations, not proof of physical
contiguity or all source pages. Extend to every page intersecting the
validated source span before asserting its complete PA list. A packed,
page-aligned 614,400-byte surface spans 150 pages; an unaligned start spans
151, and a larger stride can require more. Enumerate from the observed
length/stride, with overflow and bound checks, rather than fixing 150.

The existing 4A102 probe uses `ATS1CPR` and the 64-bit PAR read; the
[Cortex-A53 TRM, table 4-151](https://documentation-service.arm.com/static/6040c321ee937942ba301626)
documents the AArch32 PAR forms. An adapted probe must use only the already
validated source VA, preserve incoming CPSR and the fixed-r9 convention,
prevent IRQ/nested probes from overwriting PAR between translation and read,
and restore incoming interrupt state. ATS updates the PAR scratch register;
it is not a completely stateless read. Validate preservation of that state
before implementation. Do not switch TTBRs to inspect another task, add a
temporary physical alias, call `map` a second time, or issue cache/TLB
maintenance for observation. Log only after leaving the critical section.

Current TTBR0 belongs to the thread running the callback, which need not be
the producer. `ATS1CPR` against a kernel source VA proves that translation
only. Inspect producer tables in place after their identity/lifetime is
proved; do not infer their attributes from the kernel PAR.

## Exact original interfaces available for a later census

Ghidra inspection was cross-checked against the local Thumb bytes. Its
decompiler stops prematurely at some compiler thunks; use the raw table and
list operations, rather than copying its incomplete control flow.

| Original interface/state | Verified address or layout | Meaning and limitation |
| --- | --- | --- |
| `pmap_find_phys` | `0xc005fba6` | Returns a physical page number, not memory attributes; consults software shadow metadata as well as hardware descriptors |
| `pmap_extract` | `0xc005ff68` | Returns PA with byte offset; temporarily disables/restores interrupts; no alias enumeration |
| L1 entry helper | `0xc005faf8` | Table VA at pmap+0; index `(VA-start)>>20`, with start at pmap+`0x408` |
| Kernel pmap pointer/store | `0xc020e1e0` / `0xc022c70c` | Include kernel explicitly; do not assume the user-pmap list contains it |
| Pmap list and lock | `0xc022cb68` / `0xc022cb5c` | `pmap_create`/`pmap_destroy` maintain links at pmap+`0x448` and +`0x44c`; list membership/lifetime requires synchronization |
| Pmap VA bounds | +`0x408`, +`0x40c` | Creation initializes user bounds 0..`0x40000000`; read live bounds instead of assuming that ceiling for every table |
| Existing linear translation bases | `_gVirtBase=0xc022d238`, `_gPhysBase=0xc022d23c` | Stock helpers translate table PAs using their difference; existing coverage must be proved for every accessed table |
| PV head pointer | `0xc022c704` | Reverse metadata indexed only inside `_vm_first_phys.._vm_last_phys`; not a complete alias source for unmanaged/early mappings |
| Managed bounds | `0xc020e1c4`, `0xc020e1c8` | Read current values; the enlarged-RAM profile invalidates assumptions from the older RAM dump |
| Runtime CPU count | `_real_ncpus=0xc020e224` | A symbol exists; live value and absence of other writers are still unproved here |

These original 16-byte SHA-256 guards provide starting identities, not a
validated new call binding or proof that pointers are safe to dereference:

| Address | SHA-256 |
| --- | --- |
| `0xc0191494` | `66f8fcf64dab320d5c2aca642e8ddc72f7d7c957a785c66359d4accf15a5a7d4` |
| `0xc019214c` | `39fb9dd1e7f48a12dfc45349ec15cbe687ef87344e5dd5475b8f32f9c533f5c1` |
| `0xc005faf8` | `5de038a4a671933d2b9954ecdb87fcff0c6d4b87ee0f5fce3f4389d89ec55456` |
| `0xc005fba6` | `7692d6607e20bf5f1fa20e671f6bb8031c3f9c76fe748d0480cdcc2a9ce62544` |
| `0xc005ff68` | `b5135fd058e5c39f91fc9c72dc7386fd0b66e91dd07c52c40b48ba1ed89b7f6a` |
| List insertion `0xc0061bb8` | `c1bd0afd6bd02aa0f5f36afbd381fda2de069107878030c11bf694a522dd552e` |

## What a complete snapshot would require

1. Establish the PA set from every actually read source page. Correlate it
   with completed default/non-default presentations; do not assume physical
   contiguity, a fixed graphics pool, or descriptor ownership from its name.
2. Prove table/list access and synchronization in QEMU first. Confirm all
   active pmaps plus kernel/TTBR tables, stable lifetimes and exact ranges.
   On a verified single CPU a short, non-faulting snapshot with IRQ state
   preserved may prevent concurrent writers. IRQ masking alone is not a
   multicore rendezvous. Holding only the list lock does not freeze PTEs.
   Do not introduce an unverified spinlock call in the display callback.
3. Preallocate bounded native scratch space outside the critical section.
   Walk every valid L1/L2 entry of each included table and match any overlap
   with the source PA set, including section, supersection, large-page and
   small-page mappings. Include broad early linear/diagnostic aliases, not
   just mappings whose VA looks like graphics. Capture raw attributes and
   supporting controls; decode memory type, cacheability and shareability
   with the observed SCTLR/TRE and remap state.
4. Record pmap count, every traversed range/table, examined entry count,
   matched alias count, bounds/time/space caps and a completion flag. An
   unreadable table, unsupported encoding, changed list, cap hit or missing
   producer correlation makes the result incomplete. Chunking while writers
   run produces observations at different times, not one atomic census.
   UART and allocation must occur outside the snapshot. A full scan's safe
   interrupt-off duration has not been measured; do not guess it from the
   small ATS probe.
5. Correlate matching user pmaps to retained tasks and identify the actual
   producer(s). `_tasks` and its lock exist at `0xc0229cf4` and `0xc0229d0c`,
   but their traversal/task→map→pmap offsets are not validated by this study.
   Every matching user pmap matters even if a process name is unfamiliar.

This gives a table census at one instant. It cannot enumerate arbitrary
stale TLB entries or prove future aliases, CPU/DMA ownership, and outstanding
device transactions. Those require the stock/native mapping lifecycle and
coherency invariants to be verified. A pmap-entry event counter installed
after startup misses older aliases; PV alone misses unmanaged and section
aliases. Neither is an acceptable substitute for the census.

## First gate and decision

Start with the bounded kernel-only probe on a separate finite-watchdog COW
profile after the timing baseline recovers. Require a completed non-default
source receipt, correct counter/register formatting, clean default byte
identity, no new mapping/maintenance calls, successful stock display/touch
progress, automatic recovery and protected-region readbacks. Observe every
source page before calling the PA set complete. Keep the producer/all-alias
fields explicitly unresolved until the later census passes its own gates.

Root's first physical timing run reports mostly unchanged idle frames.
Its source/expansion measurements do not isolate software-compositor work
or establish animation smoothness. No cache-policy choice follows from
that workload or from this plan. If a complete, safe census or stable source
ownership cannot be established within a small diagnostic, park the cache
hook and use the measured expansion path to evaluate a separately owned
scanout buffer. Do not broaden this into a general kernel introspection tool.
