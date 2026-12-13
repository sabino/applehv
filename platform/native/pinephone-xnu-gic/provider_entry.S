/* SPDX-License-Identifier: MIT
 * Interwork original AArch32 virtual calls with soft-float EABI C bodies.
 */
.syntax unified
.thumb
.text
.macro ENTRY name
.global ahv_gic_\name\()_entry
.thumb_func
ahv_gic_\name\()_entry:
    push {r4, r9, lr}
    mov r4, sp
    bic r12, r4, #7
    mov sp, r12
    bl ahv_gic_\name
    mov sp, r4
    pop {r4, r9, pc}
.endm
ENTRY alloc
ENTRY meta_destruct
ENTRY destruct
ENTRY delete
ENTRY get_meta
ENTRY start
ENTRY unsupported
ENTRY unexpected
ENTRY unregister
ENTRY get_type
ENTRY enable
ENTRY disable
ENTRY hard_enable
ENTRY hard_disable

/* registerInterrupt carries two more AArch32 words at caller SP. Its 4A102
 * caller may have only four-byte stack alignment. Re-home both words in an
 * aligned EABI call frame before entering the original C implementation. */
.global ahv_gic_register_entry
.thumb_func
ahv_gic_register_entry:
    push {r4, r9, lr}
    mov r4, sp
    bic r12, r4, #7
    sub r12, r12, #8
    mov sp, r12
    ldr r12, [r4, #12]
    str r12, [sp]
    ldr r12, [r4, #16]
    str r12, [sp, #4]
    bl ahv_gic_register
    mov sp, r4
    pop {r4, r9, pc}
