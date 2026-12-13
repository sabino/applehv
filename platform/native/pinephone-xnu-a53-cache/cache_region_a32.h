/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A53_CACHE_REGION_A32_H
#define APPLEHV_A53_CACHE_REGION_A32_H

#include <stdint.h>

/* Cortex-A53 AArch32 EL1, cache/MMU enabled, normal mapped VA range.
 * Clean all intersecting data-cache lines to PoC, with DSB before and after.
 * MIDR and CTR.DminLine must identify an A53 with 64-byte minimum D-cache
 * lines; unexpected CPU, geometry or 32-bit end overflow parks fail-closed.
 * HCR_EL2.TPC must allow nonsecure EL1 DCCMVAC. The entry uses no stack,
 * preserves r4-r12/LR/SP, and clobbers r0-r3/APSR per AAPCS. A zero length
 * performs no line maintenance. It returns the first VA after the last line.
 */
uint32_t ahv_a53_clean_dcache_va_range(uint32_t virtual_address,
                                        uint32_t length);

#endif
