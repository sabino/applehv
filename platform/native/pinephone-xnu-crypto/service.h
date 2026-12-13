/* SPDX-License-Identifier: MIT
 * Original software IOAESAccelerator subclass for reviewed AArch32 ABIs.
 * Version-specific kernel bindings and inherited tables are injected.
 */
#ifndef AHV_NATIVE_AES_SERVICE_H
#define AHV_NATIVE_AES_SERVICE_H

#include <stdint.h>
#include "aes.h"
#include "layout.h"

typedef struct {
    const uintptr_t *object_vtable;
    const uintptr_t *meta_vtable;
    void *parent_meta;
    void *(*pre_load)(const char *name);
    int32_t (*post_load)(void *handle);
    void (*meta_construct)(void *self, const char *name,
                           void *parent, uint32_t bytes);
    void (*meta_destruct)(void *self);
    void *(*meta_lookup)(const char *name);
    void (*instance_constructed)(void *meta);
    void *(*object_alloc)(uint32_t bytes);
    void (*object_delete)(void *object, uint32_t bytes);
    void (*object_construct)(void *object, void *meta);
    void (*object_destruct)(void *object);
    int (*object_init)(void *object, void *dictionary);
    void (*object_release)(void *object);
    void *(*parent_service)(void);
    int (*attach)(void *object, void *parent);
    int (*base_start)(void *object, void *parent);
    void *(*call_allocate)(void (*function)(void), void *context);
    int (*call_enter)(void *call);
    int (*call_free)(void *call);
    int (*log)(const char *format, ...);
    void (*panic)(const char *format, ...);
    AhvAesBindings aes;
} AhvAesServiceBindings;

/* One service instance. No AES MMIO, IRQ, or fused key capability is claimed. */
int ahv_aes_service_bootstrap(const AhvAesServiceBindings *bindings);
int ahv_aes_service_bootstrap_with_layout(const AhvAesServiceBindings *bindings,
                                         const AhvAesServiceLayout *layout);

/* Borrowed boot-lifetime instance for a private operation diagnostic only. */
void *ahv_aes_service_instance(void);

#endif
