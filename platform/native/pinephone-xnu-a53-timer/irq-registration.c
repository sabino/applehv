/* SPDX-License-Identifier: MIT */
#include "irq-registration.h"

#include <stddef.h>

#define CPU_IRQ_ENABLED_WORD (0x1cu / sizeof(uint32_t))
#define CPU_IRQ_HANDLER_WORD (0xa4u / sizeof(uint32_t))
#define CPU_IRQ_CPU_WORD (0xa8u / sizeof(uint32_t))
#define CPU_IRQ_INDEX_WORD (0xacu / sizeof(uint32_t))
#define CPU_IRQ_ARG0_WORD (0xb0u / sizeof(uint32_t))
#define CPU_IRQ_ARG1_WORD (0xb4u / sizeof(uint32_t))

#if defined(__arm__)
_Static_assert(sizeof(uintptr_t) == sizeof(uint32_t),
               "The observed XNU IRQ installer uses 32-bit words");
#endif

void a53_xnu_irq_registration_init(a53_xnu_irq_registration *registration)
{
    if (!registration) {
        return;
    }
    /* Volatile byte stores keep this freestanding and helper-free. */
    volatile unsigned char *bytes = (volatile unsigned char *)registration;
    for (size_t index = 0; index < sizeof(*registration); ++index) {
        bytes[index] = 0;
    }
}

static a53_xnu_irq_status finish(a53_xnu_irq_registration *registration,
                                 a53_xnu_irq_status status)
{
    registration->status = status;
    return status;
}

a53_xnu_irq_status a53_xnu_irq_registration_apply(
    a53_xnu_irq_registration *registration,
    const a53_xnu_irq_request *requested,
    const a53_xnu_native_irq *native,
    a53_xnu_original_irq_installer original_installer)
{
    if (!registration) {
        return A53_XNU_IRQ_INVALID_ARGUMENT;
    }
    if (registration->attempted) {
        return finish(registration, A53_XNU_IRQ_ALREADY_ATTEMPTED);
    }
    if (requested) {
        registration->requested.cpu_object = requested->cpu_object;
        registration->requested.cpu_index = requested->cpu_index;
        registration->requested.controller = requested->controller;
        registration->requested.callback = requested->callback;
        registration->requested.callback_arg = requested->callback_arg;
    }
    if (!requested || !native || !original_installer ||
        !requested->cpu_object || !requested->controller ||
        !requested->callback || !native->cpu_data ||
        !native->gicc || !native->gicd || !native->sgi_callback ||
        native->gicc == native->gicd ||
        ((uintptr_t)native->cpu_data & 3u) != 0 ||
        (native->gicc & 3u) != 0 || (native->gicd & 3u) != 0 ||
        requested->cpu_object > UINT32_MAX ||
        requested->controller > UINT32_MAX ||
        requested->callback > UINT32_MAX ||
        requested->callback_arg > UINT32_MAX ||
        native->gicc > UINT32_MAX || native->gicd > UINT32_MAX ||
        native->sgi_callback > UINT32_MAX) {
        return finish(registration, A53_XNU_IRQ_INVALID_ARGUMENT);
    }
    if (requested->cpu_index != 0) {
        return finish(registration, A53_XNU_IRQ_UNSUPPORTED_CPU);
    }

    registration->native.cpu_data = native->cpu_data;
    registration->native.gicc = native->gicc;
    registration->native.gicd = native->gicd;
    registration->native.sgi_callback = native->sgi_callback;
    registration->attempted = 1;
    original_installer(requested->cpu_object, requested->cpu_index,
                       native->gicc, native->sgi_callback, native->gicd);

    /* The original installer uses current_cpu_datap(), not a CPU-data arg. */
    const volatile uint32_t *cpu = native->cpu_data;
    if (cpu[CPU_IRQ_CPU_WORD] != (uint32_t)requested->cpu_object ||
        cpu[CPU_IRQ_INDEX_WORD] != requested->cpu_index ||
        cpu[CPU_IRQ_ARG0_WORD] != (uint32_t)native->gicc ||
        cpu[CPU_IRQ_HANDLER_WORD] != (uint32_t)native->sgi_callback ||
        cpu[CPU_IRQ_ARG1_WORD] != (uint32_t)native->gicd ||
        cpu[CPU_IRQ_ENABLED_WORD] != 1u) {
        return finish(registration, A53_XNU_IRQ_INSTALL_MISMATCH);
    }
    registration->installed = 1;
    return finish(registration, A53_XNU_IRQ_OK);
}
