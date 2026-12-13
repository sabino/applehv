/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A53_LEGACY_AP_A32_H
#define APPLEHV_A53_LEGACY_AP_A32_H

#include <stdint.h>

/* Privileged AArch32 Cortex-A53, short-descriptor MMU, single-core bootstrap.
 * The caller must keep other CPUs quiescent and prevent an interrupt from
 * using the changing translation regime. The function leaves all SCTLR bits
 * except AFE and CP15BEN unchanged, invalidates this CPU's unified TLB, and
 * returns the SCTLR value read back after synchronization.
 *
 * AAPCS: r0 is the return value; r1-r12, LR, SP and condition flags are
 * unchanged. No ordinary memory or stack access occurs in this function.
 */
uint32_t ahv_a53_enable_legacy_short_descriptor_ap(void);

#endif
