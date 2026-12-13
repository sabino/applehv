# A53 legacy short-descriptor permissions

`short_descriptor_a32.S` adds two bounded ordered transitions: install both
TTBRs and invalidate local TLB state, or first-enable M/C/I after checking
the installed tables and SCTLR policy. Both require SVC ARM, A/I/F masked,
TTBCR=2, other CPUs quiescent and CP15 access allowed by EL2. They preserve
r4-r11/SP/LR and use no stack or ordinary memory. r0-r3/r12 and flags are
scratch; 0 means success and -1 rejects a readable precondition. The caller
cleans table writes to PoC and proves mapping continuity. The full enable
routine and return PC must be identity-mapped across SCTLR.M becoming one.
An unexpected readback after enable also returns -1; that caller must stop.

The [original lifecycle probe](../../baremetal/a53-lifecycle/) executes both
transitions on QEMU Cortex-A53, including a live table switch and rejected
misaligned/unsupported requests. This is architectural execution evidence;
QEMU does not establish physical cache visibility or firmware integration.

`legacy_ap_a32.S` is original MIT-licensed code for an early, single-core
AArch32 Cortex-A53 handoff. It clears `SCTLR.AFE` so existing short-descriptor
AP[0] bits retain their legacy permission meaning, and sets `SCTLR.CP15BEN`
for legacy CP15 barrier instructions. It preserves every other SCTLR bit.
`DSB; TLBIALL; DSB; ISB` synchronizes the local translation state; an initial
`DSB` completes preceding page-table writes.

Call only from privileged AArch32 with a valid short-descriptor translation
regime, other CPUs quiescent, and IRQ/FIQ use of the changing regime prevented
by the caller. The function returns the observed SCTLR in `r0`. It leaves
`r1-r12`, `SP`, `LR`, and condition flags unchanged and uses no stack or
ordinary memory access. It does not perform remote-core TLB invalidation or
switch translation format.

Primary reference: Arm, [*Cortex-A53 MPCore Processor Technical Reference
Manual*, DDI 0500E](https://documentation-service.arm.com/static/5e9075f9c8052b1608761519),
Table 4-200 (AArch32 SCTLR AFE bit 29 and CP15BEN bit 5) and Table 4-136
(AArch32 `TLBIALL`, `MCR p15,0,<Rt>,c8,c7,0`). The Arm table describes
`TLBIALL` as a unified local TLB invalidation; this helper deliberately
requires other cores to be quiescent rather than claiming system-wide
invalidation.

The 4A102 diagnostic under ignored `work/native-xnu-continuing-afe-030/`
measured an AFE access-flag fault on the mapped commpage and verified the
AFE-clear/CP15BEN-set adjustment in QEMU for 40 seconds. That diagnostic is
private and was not physically executed. The helper is not yet linked into a
physical boot image.
