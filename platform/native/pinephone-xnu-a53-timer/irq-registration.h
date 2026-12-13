/* SPDX-License-Identifier: MIT
 * AArch32 XNU IRQ registration boundary for the A53/GIC diagnostic.
 * All firmware bindings and mapped addresses are supplied by the caller.
 */
#ifndef AHV_A53_XNU_IRQ_REGISTRATION_H
#define AHV_A53_XNU_IRQ_REGISTRATION_H

#include <stdint.h>

/* Observed 4A102 ABI: r0-r3 and the fifth word on the caller's stack. */
typedef void (*a53_xnu_original_irq_installer)(uintptr_t cpu_object,
                                                uint32_t cpu_index,
                                                uintptr_t controller,
                                                uintptr_t callback,
                                                uintptr_t callback_arg);

typedef struct {
    uintptr_t cpu_object;
    uint32_t cpu_index;
    uintptr_t controller;
    uintptr_t callback;
    uintptr_t callback_arg;
} a53_xnu_irq_request;

typedef struct {
    volatile uint32_t *cpu_data;
    uintptr_t gicc;
    uintptr_t gicd;
    uintptr_t sgi_callback;
} a53_xnu_native_irq;

typedef enum {
    A53_XNU_IRQ_OK = 0,
    A53_XNU_IRQ_INVALID_ARGUMENT,
    A53_XNU_IRQ_UNSUPPORTED_CPU,
    A53_XNU_IRQ_ALREADY_ATTEMPTED,
    A53_XNU_IRQ_INSTALL_MISMATCH,
} a53_xnu_irq_status;

typedef struct {
    a53_xnu_irq_request requested;
    a53_xnu_native_irq native;
    a53_xnu_irq_status status;
    uint32_t attempted;
    uint32_t installed;
} a53_xnu_irq_registration;

void a53_xnu_irq_registration_init(a53_xnu_irq_registration *registration);

/*
 * Install only the native SGI callback. The legacy tuple is retained for
 * diagnosis and is never dispatched as a GIC interrupt. The installer owns
 * interrupt-enable restoration and other original XNU side effects.
 */
a53_xnu_irq_status a53_xnu_irq_registration_apply(
    a53_xnu_irq_registration *registration,
    const a53_xnu_irq_request *requested,
    const a53_xnu_native_irq *native,
    a53_xnu_original_irq_installer original_installer);

#endif
