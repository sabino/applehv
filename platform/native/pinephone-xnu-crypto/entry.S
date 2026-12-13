/* SPDX-License-Identifier: MIT
 * Re-align legacy kernel stacks before entering C; preserve fixed r9.
 */
.syntax unified
.thumb
.text
.macro ENTRY name
.global ahv_aes_service_\name\()_entry
.thumb_func
ahv_aes_service_\name\()_entry:
    push {r4, r9, lr}
    mov r4, sp
    bic r12, r4, #7
    mov sp, r12
    bl ahv_aes_service_\name
    mov sp, r4
    pop {r4, r9, pc}
.endm
ENTRY bootstrap
ENTRY bootstrap_with_layout
ENTRY alloc
ENTRY meta_destruct
ENTRY destruct
ENTRY delete
ENTRY get_meta
ENTRY start
ENTRY async
ENTRY sync
ENTRY schedule
ENTRY deliver
