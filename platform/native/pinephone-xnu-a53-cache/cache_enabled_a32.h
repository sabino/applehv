/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A53_CACHE_ENABLED_A32_H
#define APPLEHV_A53_CACHE_ENABLED_A32_H

/* AArch32 EL1 Cortex-A53 only; valid aligned stack and accessible CP15
 * cache registers required. D-cache may be ON. Returns 0 after all A53
 * data/unified cache sets and ways are cleaned+invalidated, -1 for an
 * unsupported MIDR/CLIDR/CCSIDR geometry. Preserves r1-r12, LR, CPSR
 * flags and interrupt masks. r0 is the sole output. No calls or ordinary
 * memory writes occur between the pre-loop and post-loop DSBs.
 */
int ahv_a53_clean_invalidate_all_enabled(void);

/* Identical ABI, geometry checks and ordering, but clean-only (DC CSW).
 * Used where the legacy caller requires dirty data written to PoC while
 * retaining valid lines. No cache line is invalidated by this entry.
 */
int ahv_a53_clean_all_enabled(void);

#endif
