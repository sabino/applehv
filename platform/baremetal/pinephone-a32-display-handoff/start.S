/* SPDX-License-Identifier: MIT
 * Direct physical AArch32 SVC entry from a reviewed EL2 transition.
 */
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_display_entry
.type a32_display_entry, %function
a32_display_entry:
    ldr sp, =0x43100000
    ldr r1, =vectors
    mcr p15, 0, r1, c12, c0, 0
    isb
    bl a32_display_main
park:
    wfe
    b park

.balign 32
vectors:
    b park
    b park
    b park
    b park
    b park
    b park
    b park
    b park
