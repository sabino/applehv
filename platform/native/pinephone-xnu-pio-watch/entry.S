.syntax unified
.section .text, "ax", %progbits
.arm
.global pio_watch_irq_entry
pio_watch_irq_entry:
    push {r0-r3, r12, lr}
    ldr r1, =0xc06d8904         /* pinned ahv_timer_irqs */
    ldr r0, [r1]
    add r0, r0, #1
    str r0, [r1]
    ldr r12, =pio_watch_tick
    blx r12
    pop {r0-r3, r12, lr}
    mov r0, #2                 /* displaced timer-path instruction */
    ldr pc, =0xc06d0468

.global pio_watch_heartbeat_entry
pio_watch_heartbeat_entry:
    push {r0-r3, r12, lr}
    ldr r12, =pio_watch_report
    blx r12
    pop {r0-r3, r12, lr}
    push {r0-r12, lr}          /* displaced heartbeat prologue */
    ldr pc, =0xc06d82bc

.thumb
.thumb_func
.global pio_watch_anx_wrapper
pio_watch_anx_wrapper:
    push {r3, lr}
    ldr r3, =pio_watch_pre
    blx r3
    ldr r3, =0xc06d8ab3      /* original ahv_anx_off */
    blx r3
    ldr r3, =pio_watch_arm
    blx r3
    pop {r3, pc}
