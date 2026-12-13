/*
 * Minimal AArch64 target for proving that an already-armed A64 watchdog
 * survives sunxi-fel reset64. DRAM must have been initialized by SPL first.
 * No stack, MMIO, interrupt configuration, storage, or firmware calls.
 */
.section .text.entry, "ax", %progbits
.p2align 2
.global _start
.type _start, %function
_start:
1:
    wfe
    b 1b
.size _start, . - _start
