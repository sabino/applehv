# Bounded Cortex-A53 lifecycle

This original code implements a cold-entry, one-CPU AArch32 platform contract.
It does not implement ARM1176 peripheral-port hardware, deep suspend/resume,
secondary CPU startup, or a general ARMv6 virtual CPU.

ARM1176's PPMR can override translation-table memory attributes and route
accesses to its peripheral port even with the MMU disabled. Cortex-A53 has
no equivalent port. `ahv_a53_legacy_port_state` therefore returns disabled
state only after the caller establishes the native lifecycle contract. A
zero return is a deliberate statement about the native platform; it does
not emulate the old override/routing behavior. Private integration must
also guard the old low-reset restore and deep-sleep entry before they
mutate state. The independently copyable 16-byte guard masks IRQ/FIQ and
parks without memory accesses, a stack, or an automatic reset.

`ahv_a53_cold_prepare` requires Cortex-A53, SVC ARM, A/I/F masked, and M/C/I
already off. It sets the little-endian short-descriptor policy, CP15BEN and
TTBCR.N=2, with local barriers and invalidation. It preserves r4-r11, SP and
LR; r0-r3, r12 and condition flags are scratch. It cannot clean a previous
producer's dirty payload: the producer must complete that work to PoC.
The C initializer checks actual MIDR, MPIDR, CTR, CLIDR, CPSR, SCTLR, TTBCR
and aligned scratch SP. Its policy attestations separately require one
online CPU, other CPUs quiescent, payload visibility, low-reset/deep-sleep
guards, reviewed Device mappings, a drained reset path and absence of the
legacy peripheral port. These are integration obligations, not facts
inferred by the library.

`el2_receipt.S` is a separately built AArch64 EL2 entry. After final EL2
configuration and before ERET, it reads HCR/CPTR/HSTR into offsets 32/36/40
of a 64-byte-aligned `AhvA53EntrySample`, publishes the A53E marker at 44,
cleans that line to PoC, and completes DSB/ISB. The A32 sampler fills only
the first eight words. EL1 cannot synthesize this receipt: runtime adapter
eligibility relies on the resident monitor keeping the recorded policy
immutable. The bounded policy requires every HCR bit except SWIO (bit 1)
clear, HSTR=0, and CPTR trap bits clear. Cortex-A53 defines SWIO as RES1
(DDI 0500E, section 4.3.36, page 4-68). Its set/way invalidate operations
already perform a clean and invalidate regardless of SWIO (section 6.2.4).
Both the physical HCR readback `0x2` and the test model's `0x0` are accepted;
the raw receipt is preserved. All other HCR bits remain rejected at cold
entry and runtime eligibility. EL3 permissions remain a separate platform
obligation. Synthetic tests reproduce the twelve-word physical entry sample
and reject each other HCR bit both alone and combined with SWIO; they do not
execute hardware.

`ahv_a53_wfi_idle` preserves registers, flags and masks and issues
DSB/WFI/ISB. Native timer and interrupt handling remain the caller's work.
Live MMU integration uses the ordered helpers in
[`../pinephone-xnu-a53-mmu`](../pinephone-xnu-a53-mmu/README.md). Private
wrappers must establish A/I/F masking around those helpers and restore
the original masks afterward; ordinary stock callers can arrive with A
clear. The code, scratch stack and return addresses must remain valid
across translation changes. Physical-to-virtual state-pointer conversion
belongs to the caller's proven mapping lifetime.

Reset is separate from unsupported-resume handling. The C reset operation
invokes the storage drain first and never requests reset after its failure.
The A32 backend arms WDOG0 for a two-second whole-system reset through an
explicitly supplied Device VA immediately before issuing the resident AHVR
HVC service. Zero omits the net; no watchdog is armed during normal runtime.
It preserves unrelated CFG/MODE fields and uses the mandatory reload key.
An unexpected HVC return parks with the net already armed. A returned callback is recorded as failure,
never as a successful reset. The resident EL2 handler qualifies origin and
implements PSCI/system-watchdog reset; no firmware address is embedded here.

The original [execution probe](../../baremetal/a53-lifecycle/) runs in QEMU
TCG without Apple input. It exercises the actual A32/A64 helpers, both cache
operations and register/flag/mask/CSSELR preservation, MMU enable and table
switch, rejected invalid transitions, relocated guard, WFI trap, and reset
HVC with an ordinary-RAM fallback sink. EL2 test instrumentation checks
set/way operands against independently read cache geometry; an intentionally
wrong count fails. This does not prove physical cache effects, actual timer
wakeup, real watchdog reset, or either private firmware integration. Those
need separate candidate-specific execution receipts.

Primary references: Arm [ARM1176JZF-S TRM, DDI 0333H](https://documentation-service.arm.com/static/5e8e358afd977155116a8b47),
section 3.2.49 (PPMR), and [Cortex-A53 TRM, DDI 0500E](https://documentation-service.arm.com/static/5e9075f9c8052b1608761519),
AArch32 CP15 register/cache-operation tables, including SCTLR (Table 4-200),
CPACR (Table 4-202) and local TLBIALL (Table 4-136). Reset wiring retains
the separately reviewed original A64 PSCI/watchdog backend. No Apple code,
firmware, or derived binaries are included in this directory.
