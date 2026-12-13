# Cortex-A53 early cache maintenance

These original MIT helpers target a **private, measured** AArch32 EL1 adapter.
The whole-cache assembly entry is exercised inside a private XNU QEMU run
and was included in physical candidate run028. A later private graphical
checkpoint reached the VM return. The C entry remains unintegrated. See the
[physical checkpoint evidence](../../../docs/73-pinephone-mmu-transition.md).
`cache_a32.c` requires MMU and D-cache disabled, IRQ/FIQ masked, and a valid
eight-byte-aligned stack. Compile its two C sources with `-ffixed-r9`; an
entry trampoline must preserve the old kernel's live registers and flags
around the AAPCS call. `cache_enabled_a32.S` is a separate entry for the
later XNU VM path where D-cache is ON. It preserves r1-r12 (including r9),
LR and CPSR, temporarily masks IRQ/FIQ, and makes no calls or ordinary
memory writes during the set/way loops. It requires a valid aligned stack.
For either helper, error return must stop the handoff.

`cache_enabled_a32.S` also exports `ahv_a53_clean_all_enabled` with the
same register/flags contract and shared geometry walker. It uses DC CSW
to preserve clean-only semantics; the existing
`ahv_a53_clean_invalidate_all_enabled` continues to use DC CISW. Both
entries preserve CSSELR. The new entry is an original library addition;
it does not change an accepted firmware profile or establish physical
cache correctness.

`cache_region_a32.S` is a separate **range** clean for mapped normal-memory
VAs with MMU and D-cache enabled at AArch32 EL1. It checks MIDR for A53 and
`CTR.DminLine` for 64-byte lines, cleans every intersecting line to PoC with
DCCMVAC, and brackets maintenance with DSB SY. It preserves r4–r12, LR and SP
without using the stack; r0–r3 and flags are caller-clobbered. A zero length
does no line maintenance. It parks on unsupported CPU/geometry or VA-end
overflow because the measured legacy mapping caller does not check status.
`geometry.c` exposes a host-side range plan to test alignment, line coverage,
and rejection cases. `tests/test_a53_cache_asm.py` cross-builds and inspects
the actual AArch32 object. The range helper was exercised at the private
4A102 `_pmap_map_bd` PTE-clean callsite in QEMU and a bounded physical
diagnostic; the physical camera showed the cache-return and pmap-return
markers with this helper. The firmware-derived callsite binding stays in
ignored `work/`, and the helper is not yet a general XNU cache policy.

Arm's Cortex-A53 TRM (ARM DDI 0500E, CTR and CP15 tables) specifies the
64-byte minimum data line and DCCMVAC encoding. Its HCR_EL2 description says
TPC bit 23 can trap nonsecure EL1 clean-by-VA operations to EL2. This helper
requires that trap to be disabled; the current handoff monitor does not
explicitly set TPC, and its physical value has not been independently read.

`cache_a32.c` checks MIDR, walks CLIDR data/unified levels through LoC, reads
each selected CCSIDR, and issues DC CISW for every described set and way. It
restores CSSELR and uses DSB/ISB around the operation. The portable
`geometry.c` handles a one-way cache without shifting by 32 and rejects
unsupported line size, level, capacity, and operand overlap. This adapter
expects the A53's 64-byte line; it does not implement CCIDX or other CPUs.

The need is measurable: original 4A102 startup at physical
`0x500608fc..0x50060914` increments the set operand by `0x20`, whereas Arm's
[Cortex-A53 TRM, §6.1](https://documentation-service.arm.com/static/6040c321ee937942ba301626)
specifies a 64-byte L1 data line and four ways. For a 32 KiB configuration,
the old 128-iteration loop addresses only 64 of 128 sets. The source-backed
NuttX handoff already calls `up_clean_dcache_all()` and disables D-cache, so
that mismatch has **not** been established as the cause of the current
physical pre-console stop. Arm's
[MMU boot note, §4.3.3](https://documentation-service.arm.com/static/5ed11732ca06a95ce53f8f2c)
also shows DSB/ISB when enabling AArch32 MMU and caches; the existing XNU
entry has no such barriers around its final CP15 sequence.
