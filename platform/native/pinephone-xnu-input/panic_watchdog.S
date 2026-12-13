/* SPDX-License-Identifier: MIT
 * 4A102 _panic entry: request WDOG0's shortest whole-system reset, then
 * replay the two displaced Thumb pushes. No logging or firmware data access.
 */
.syntax unified
.thumb
.section .text, "ax", %progbits
.thumb_func
.global ahv_panic_watchdog_entry
ahv_panic_watchdog_entry:
    push {r0-r4, lr}
    ldr r4, =AHV_WDOG_PAGE_WORD_VA
    ldr r4, [r4]
    cmp r4, #0
    beq 1f
    movs r0, #1
    str.w r0, [r4, #0xb8]  /* MODE: enable, 0.5 s */
    ldr r0, =0x14af
    str.w r0, [r4, #0xb0]  /* reload once; IRQ hook skips non-0x51 mode */
    dsb sy
1:  ldr lr, [sp, #20]
    pop {r0-r4}
    add sp, sp, #4
    push {r0-r3}             /* c0019790: 0f b4 */
    push {r4-r7, lr}         /* c0019792: f0 b5 */
    ldr r12, =0xc0019795
    bx r12
