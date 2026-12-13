/* SPDX-License-Identifier: MIT */
/* Legacy observers replay guarded prologues. Logical SPI never falls
 * through to a Samsung hardware method for an unrecognized transfer. */
.syntax unified
.thumb
.section .text, "ax", %progbits

.thumb_func
.global ahv_touch_spi_transfer_entry
ahv_touch_spi_transfer_entry:
    mov r12, sp
    push {r0-r3, r12, lr}
    sub sp, sp, #8
    str lr, [sp]
    str r12, [sp, #4]
    blx ahv_touch_spi_transfer_observe
    cmp r0, #1
    beq 2f
    cmp r0, #2
    beq 3f
#if AHV_Z2_LOGICAL_SPI
    b 3f
#else
    add sp, sp, #8
    pop {r0-r3, r12, lr}
    push {r4-r7, lr}           /* c015b7ec: f0 b5 */
    mov r6, r11               /* c015b7ee: 5e 46 */
    ldr r12, =AHV_TOUCH_SPI_TRANSFER_RESUME
    bx r12
#endif
2:  add sp, sp, #8
    pop {r0-r3, r12, lr}
    movs r0, #0              /* synchronous IOReturnSuccess; no callback */
    bx lr
3:  add sp, sp, #8
    pop {r0-r3, r12, lr}
    ldr r0, =0xe00002c7    /* kIOReturnUnsupported, no callback queued */
    bx lr

.thumb_func
.global ahv_touch_spi_wrapper_entry
ahv_touch_spi_wrapper_entry:
    mov r12, sp
    push {r0-r3, r12, lr}
    sub sp, sp, #8
    str lr, [sp]
    str r12, [sp, #4]
    blx ahv_touch_spi_wrapper_observe
    cmp r0, #1
    beq 1f
    cmp r0, #2
    beq 2f
#if AHV_Z2_LOGICAL_SPI
    b 2f
#else
    add sp, sp, #8
    pop {r0-r3, r12, lr}
    push {r4-r7, lr}          /* c015b970: f0 b5 */
    add r7, sp, #12          /* c015b972: 03 af */
    ldr r12, =AHV_TOUCH_SPI_WRAPPER_RESUME
    bx r12
#endif
1:  add sp, sp, #8
    pop {r0-r3, r12, lr}
    movs r0, #0              /* IOReturnSuccess */
    bx lr
2:  add sp, sp, #8
    pop {r0-r3, r12, lr}
    ldr r0, =0xe00002c7    /* kIOReturnUnsupported */
    bx lr

#if !AHV_Z2_LOGICAL_SPI
.thumb_func
.global ahv_touch_spi_enqueue_entry
ahv_touch_spi_enqueue_entry:
    push {r0-r3, r12, lr}
    blx ahv_touch_spi_enqueue_observe
    pop {r0-r3, r12, lr}
    push {r4, r5, r7, lr}     /* c015b32e: b0 b5 */
    movs r3, #0x70            /* c015b330: 70 23 */
    ldr r12, =AHV_TOUCH_SPI_ENQUEUE_RESUME
    bx r12

.arm
.align 2
.global ahv_z2_driver_setup_entry
ahv_z2_driver_setup_entry:
    push {r0-r3, r12, lr}
    bl ahv_touch_driver_setup_observe
    pop {r0-r3, r12, lr}
    push {r4, r5, r7, lr}     /* c044677c: b0 40 2d e9 */
    mov r4, r0                /* c0446780: 00 40 a0 e1 */
    ldr r12, =AHV_Z2_DRIVER_SETUP_RESUME
    bx r12
#endif
