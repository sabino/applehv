/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A53_SHORT_DESCRIPTOR_A32_H
#define APPLEHV_A53_SHORT_DESCRIPTOR_A32_H

#include <stdint.h>

/* Bounded native policy shared by the reviewed ARMv6 input builds. */
#define AHV_A53_SCTLR_REQUIRED 0x00c0183du
#define AHV_A53_SCTLR_ALLOWED 0x00c5383du

/* Both entries require an A53, A32 SVC with A/I/F masked, one CPU online,
 * EL2 CP15 traps disabled, TTBCR exactly 2 (short descriptors, N=2), AFE/TRE
 * clear and CP15BEN set. They reject a violated readable precondition before
 * any CP15 write and return -1. Success is 0. r0-r3/r12/APSR are scratch;
 * r4-r11/SP/LR are preserved, with no stack or ordinary memory accesses.
 *
 * The caller MUST first clean dirty table writes to PoC and prove that code,
 * stack, exception vectors and all live data are valid under both mappings.
 * The helpers cannot prove descriptor contents or remote CPU quiescence.
 */

/* Switch both tables, ISB, then invalidate local TLB and complete DSB/ISB.
 * TTBR0 base: 4 KiB aligned; TTBR1 base: 16 KiB aligned. Only outer-cache
 * attributes [4:3] may be supplied; no zero base. M may be off or on. */
int ahv_a53_switch_short_descriptor_tables(uint32_t ttbr0, uint32_t ttbr1);

/* First enable only: current M/C/I must all be off. Validate both installed
 * table bases, invalidate local TLB/I-cache, select domain0 client, then
 * write SCTLR and ISB before returning. desired_sctlr includes all REQUIRED
 * bits and may additionally set nTWE/nTWI/V from ALLOWED. It cannot change
 * endian, descriptor permission interpretation or exception instruction set.
 * The entire enable routine AND its return address must be identity-mapped;
 * this function does not synthesize a physical-to-virtual continuation. */
int ahv_a53_enable_short_descriptor_mmu(uint32_t desired_sctlr);

#endif
