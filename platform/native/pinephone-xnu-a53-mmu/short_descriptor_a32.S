/* SPDX-License-Identifier: MIT; bounded native A53 short-descriptor switch. */
.syntax unified
.arm
.text
.balign 4

.macro check_cpu_mode failure
    mrs r2, cpsr
    ubfx r2, r2, #0, #10
    movw r3, #0x1d3
    cmp r2, r3
    bne \failure
    mrc p15,0,r2,c0,c0,0
    mov r3, r2, lsr #24
    cmp r3, #0x41
    bne \failure
    ubfx r2, r2, #4, #12
    movw r3, #0xd03
    cmp r2, r3
    bne \failure
    mrc p15,0,r2,c2,c0,2
    cmp r2, #2
    bne \failure
    mrc p15,0,r2,c1,c0,0
    movw r3, #0x383d
    movt r3, #0x00c5          /* Allowed ARMv6-compatible SCTLR fields. */
    bic r12, r2, r3
    cmp r12, #0
    bne \failure
    movw r3, #0x0838
    movt r3, #0x00c0          /* RES1 and CP15BEN even with M/C/I off. */
    and r12, r2, r3
    cmp r12, r3
    bne \failure
.endm

.macro check_table value, alignment_mask, failure
    bic r2, \value, #0x18     /* Only reviewed outer-cache attributes. */
    cmp r2, #0
    beq \failure
    movw r3, #\alignment_mask
    tst r2, r3
    bne \failure
.endm

.global ahv_a53_switch_short_descriptor_tables
.type ahv_a53_switch_short_descriptor_tables,%function
ahv_a53_switch_short_descriptor_tables:
    check_cpu_mode .Ltables_bad
    check_table r0, 0x0fff, .Ltables_bad
    check_table r1, 0x3fff, .Ltables_bad
    dsb sy                   /* Caller already cleaned page-table writes. */
    mcr p15,0,r0,c2,c0,0
    mcr p15,0,r1,c2,c0,1
    isb sy
    mov r2, #0
    mcr p15,0,r2,c8,c7,0
    dsb sy
    isb sy
    mov r0, #0
    bx lr
.Ltables_bad:
    mvn r0, #0
    bx lr
.size ahv_a53_switch_short_descriptor_tables,.-ahv_a53_switch_short_descriptor_tables

.global ahv_a53_enable_short_descriptor_mmu
.type ahv_a53_enable_short_descriptor_mmu,%function
ahv_a53_enable_short_descriptor_mmu:
    check_cpu_mode .Lenable_bad
    movw r3, #0x1005
    tst r2, r3               /* check_cpu_mode leaves current SCTLR in r2. */
    bne .Lenable_bad
    movw r3, #0x383d
    movt r3, #0x00c5
    bic r2, r0, r3
    cmp r2, #0
    bne .Lenable_bad
    movw r3, #0x183d
    movt r3, #0x00c0
    and r2, r0, r3
    cmp r2, r3
    bne .Lenable_bad
    mrc p15,0,r1,c2,c0,0
    check_table r1, 0x0fff, .Lenable_bad
    mrc p15,0,r1,c2,c0,1
    check_table r1, 0x3fff, .Lenable_bad
    dsb sy
    mov r1, #0
    mcr p15,0,r1,c8,c7,0
    mcr p15,0,r1,c7,c5,0
    dsb sy
    isb sy
    mov r1, #1
    mcr p15,0,r1,c3,c0,0      /* Domain0 client; all other domains denied. */
    mcr p15,0,r0,c1,c0,0
    isb sy                   /* Following instructions use the new regime. */
    mrc p15,0,r1,c1,c0,0
    cmp r1, r0
    bne .Lenable_bad          /* Caller stops on unexpected readback. */
    mov r0, #0
    bx lr
.Lenable_bad:
    mvn r0, #0
    bx lr
.size ahv_a53_enable_short_descriptor_mmu,.-ahv_a53_enable_short_descriptor_mmu
