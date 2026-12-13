/* SPDX-License-Identifier: MIT
 * Select the legacy AP permission model for AArch32 short descriptors.
 * The accompanying header defines the caller's privileged/quiescent contract.
 */
.syntax unified
.arm
.text
.balign 4
.global ahv_a53_enable_legacy_short_descriptor_ap
.type ahv_a53_enable_legacy_short_descriptor_ap,%function
ahv_a53_enable_legacy_short_descriptor_ap:
    dsb sy                      /* Complete preceding table writes. */
    mrc p15,0,r0,c1,c0,0       /* SCTLR. */
    bic r0,r0,#0x20000000      /* AFE=0: AP[0] is a permission bit. */
    orr r0,r0,#0x20            /* CP15BEN=1: legacy CP15 barriers. */
    mcr p15,0,r0,c1,c0,0
    dsb sy
    mcr p15,0,r0,c8,c7,0       /* TLBIALL on this CPU. */
    dsb sy
    isb
    mrc p15,0,r0,c1,c0,0       /* Return observed SCTLR. */
    bx lr
.size ahv_a53_enable_legacy_short_descriptor_ap,.-ahv_a53_enable_legacy_short_descriptor_ap
