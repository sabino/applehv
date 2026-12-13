/* SPDX-License-Identifier: MIT
 * Align legacy four-byte stacks before calling original EABI C functions.
 * Preserve r9 across callbacks; raw method pointers retain their state bit.
 */
.syntax unified
.thumb
.text
.macro ENTRY name
.global ahv_mmc_\name\()_entry
.thumb_func
ahv_mmc_\name\()_entry:
    push {r4, r9, lr}
    mov r4, sp
    bic r12, r4, #7
    mov sp, r12
    bl ahv_mmc_\name
    mov sp, r4
    pop {r4, r9, pc}
.endm
ENTRY alloc
ENTRY meta_destruct
ENTRY destruct
ENTRY delete
ENTRY get_meta
ENTRY unsupported
ENTRY capacities
ENTRY sync
ENTRY vendor
ENTRY product
ENTRY revision
ENTRY info
ENTRY block_size
ENTRY false
ENTRY true
ENTRY max_transfer
ENTRY max_block
ENTRY media
ENTRY poll
ENTRY deliver

.global ahv_mmc_read_entry
.thumb_func
ahv_mmc_read_entry:
    push {r4, r9, lr}
    mov r4, sp
    bic r12, r4, #7
    mov sp, r12
    sub sp, sp, #16
    ldr r12, [r4, #12]
    str r12, [sp]
    ldr r12, [r4, #16]
    str r12, [sp, #4]
    ldr r12, [r4, #20]
    str r12, [sp, #8]
    ldr r12, [r4, #8] /* Original storage caller's saved LR. */
    str r12, [sp, #12]
    bl ahv_mmc_read
    mov sp, r4
    pop {r4, r9, pc}
