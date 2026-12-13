/* SPDX-License-Identifier: MIT
 * Named 4A102 IOInterruptController service with MMC2 ID94 support only.
 * Firmware locations, inherited tables, and IOKit calls are private inputs.
 */
#ifndef AHV_PINEPHONE_XNU_GIC_PROVIDER_H
#define AHV_PINEPHONE_XNU_GIC_PROVIDER_H

#include "gic_core.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uintptr_t *object_vtable;
    const uintptr_t *meta_vtable;
    void *parent_meta;
    void *(*pre_load)(const char *name);
    int32_t (*post_load)(void *handle);
    void (*meta_construct)(void *self, const char *name,
                           void *parent, uint32_t size);
    void (*meta_destruct)(void *meta);
    void *(*meta_lookup)(const char *name);
    void (*instance_constructed)(void *meta);
    void *(*object_alloc)(uint32_t size);
    void (*object_delete)(void *object, uint32_t size);
    void (*object_construct)(void *object, void *meta);
    void (*object_destruct)(void *object);
    int (*object_init)(void *object, void *dictionary);
    int (*object_start)(void *object, void *provider);
    void (*object_release)(void *object);
    int (*attach)(void *object, void *provider);
    void (*register_service)(void *object, uint32_t options);
    int (*is_arm_io_provider)(void *provider);
    const char *(*symbol_cstring)(void *symbol);
    /* Must confirm dictionary publication by nonblocking lookup. */
    int (*publish_controller)(void *symbol, void *controller);
    uintptr_t (*map_io)(uintptr_t physical, uintptr_t size);
    uint32_t (*read32)(uintptr_t mapped, uint32_t offset);
    void (*write32)(uintptr_t mapped, uint32_t offset, uint32_t value);
    void *(*lock_alloc)(void);
    void (*lock_free)(void *lock);
    /* The adapter resolves one 4A102 OSData specifier from a registered
     * IOService; it must not manufacture a vector number on failure. */
    int (*resolve_vector)(void *consumer, int source, uint32_t *vector);
    int32_t (*base_register_interrupt)(void *controller, void *consumer,
             int source, void *target, void (*action)(void *, void *, void *, int),
             void *refcon);
    int32_t (*base_unregister_interrupt)(void *controller, void *consumer,
                                          int source);
    int32_t (*base_get_interrupt_type)(void *controller, void *consumer,
                                       int source, int *type);
    int32_t (*base_enable_interrupt)(void *controller, void *consumer,
                                     int source);
    int32_t (*base_disable_interrupt)(void *controller, void *consumer,
                                      int source);
    void *provider;
    void *controller_symbol;
    const char *expected_controller_name;
    int (*log)(const char *format, ...);
    void (*panic)(const char *format, ...);
} AhvGicProviderBindings;

/* One named service for one explicitly supplied AppleARMIODevice nub. */
int ahv_gic_provider_bootstrap(const AhvGicProviderBindings *bindings);

/* Called only for a full IAR whose low ten bits are MMC2's absolute ID 94.
 * Returns nonzero without EOI for an unsupported or unregistered source.
 */
int ahv_gic_dispatch_mmc2(uint32_t full_iar);

#endif
