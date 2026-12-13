/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A53_CACHE_A32_H
#define APPLEHV_A53_CACHE_A32_H

/* AArch32 EL1, Cortex-A53 only. Preconditions: MMU and D-cache disabled,
 * valid aligned stack, IRQ/FIQ masked. This follows AAPCS and may change
 * caller-saved registers and flags; an entry trampoline must preserve any
 * original kernel live state. Compile with -ffixed-r9 for the 4A102 ABI.
 * Returns 0 after all data/unified cache levels through LoC are covered.
 */
int ahv_a53_clean_invalidate_all(void);

#endif
