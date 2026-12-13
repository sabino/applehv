/* SPDX-License-Identifier: MIT */
#include "provider.h"

#define UNSUPPORTED ((int32_t)0xe00002c7u)
#define OBJECT_BYTES 0x5cu
#define OBJECT_WORDS (0x388u / 4u)
#define META_WORDS (0x18u / 4u)
#define META_TABLE_WORDS (0x50u / 4u)
#define VECTOR_COUNT (AHV_GIC_MMC2_ID + 1u)

typedef void (*GicAction)(void *, void *, void *, int);
typedef struct {
    volatile uint8_t active, disabled, soft_disabled, registered;
    void *lock;
    void *consumer;
    int source;
    void *target;
    GicAction action;
    void *refcon;
    void *shared;
} XnuVector;
#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(XnuVector) == 0x20u, "4A102 vector stride");
_Static_assert(offsetof(XnuVector, action) == 0x14u, "4A102 action slot");
#endif

/* These offsets are measured 4A102 virtual slots; no Apple bytes are copied. */
#define SET(table, offset, name) \
    (table)[(offset) / 4u] = (uintptr_t)ahv_gic_##name##_entry

static struct {
    AhvGicProviderBindings api;
    AhvGicView view;
    uintptr_t meta[META_WORDS];
    uintptr_t meta_table[META_TABLE_WORDS];
    uintptr_t object_table[OBJECT_WORDS];
    XnuVector vectors[VECTOR_COUNT];
    void *object;
    unsigned phase;
    volatile uint32_t delivered;
    volatile uint32_t last_iar;
} state __attribute__((section(".data"))) = {0};

static const char class_name[] = "AppleHVA64GICInterruptController";

#define ENTRY(name) extern void ahv_gic_##name##_entry(void)
ENTRY(alloc); ENTRY(meta_destruct); ENTRY(destruct); ENTRY(delete);
ENTRY(get_meta); ENTRY(start); ENTRY(unsupported); ENTRY(unexpected);
ENTRY(register); ENTRY(unregister); ENTRY(get_type); ENTRY(enable);
ENTRY(disable); ENTRY(hard_enable); ENTRY(hard_disable);
#undef ENTRY

static int same_string(const char *left, const char *right)
{
    if (!left || !right) return 0;
    while (*left && *left == *right) { left++; right++; }
    return *left == *right;
}

static int valid_controller_name(const char *name)
{
    static const char prefix[] = "IOInterruptController";
    unsigned i = 0;
    if (!name) return 0;
    while (prefix[i]) {
        if (name[i] != prefix[i]) return 0;
        i++;
    }
    for (unsigned digit = 0; digit < 8; digit++, i++) {
        char c = name[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return 0;
    }
    return name[i] == '\0';
}

static uintptr_t map_io(void *context, uintptr_t physical, uint32_t bytes)
{
    (void)context;
    return state.api.map_io(physical, bytes);
}

static uint32_t read32(void *context, uintptr_t mapped, uint32_t offset)
{
    (void)context;
    return state.api.read32(mapped, offset);
}

static void write32(void *context, uintptr_t mapped, uint32_t offset,
                    uint32_t value)
{
    (void)context;
    state.api.write32(mapped, offset, value);
}

static int valid_request(void *object, void *consumer, int source)
{
    uint32_t vector = UINT32_MAX;
    return state.phase == 2 && object == state.object && consumer &&
           state.api.resolve_vector(consumer, source, &vector) &&
           vector == AHV_GIC_MMC2_ID;
}

void *ahv_gic_get_meta(void *object)
{
    (void)object;
    return state.meta;
}

void *ahv_gic_alloc(void *meta)
{
    (void)meta;
    void *object = state.api.object_alloc(OBJECT_BYTES);
    if (object) {
        state.api.object_construct(object, state.meta);
        *(uintptr_t **)object = state.object_table;
        state.api.instance_constructed(state.meta);
    }
    return object;
}

void ahv_gic_meta_destruct(void *meta)
{
    *(uintptr_t **)meta = state.meta_table;
    state.api.meta_destruct(meta);
}

void ahv_gic_destruct(void *object)
{
    if (object == state.object) {
        ahv_gic_mmc2_disable(&state.view, write32, 0);
        if (state.vectors[AHV_GIC_MMC2_ID].lock)
            state.api.lock_free(state.vectors[AHV_GIC_MMC2_ID].lock);
        state.vectors[AHV_GIC_MMC2_ID].lock = 0;
        state.object = 0;
        state.phase = 0;
    }
    *(uintptr_t **)object = state.object_table;
    state.api.object_destruct(object);
}

void ahv_gic_delete(void *object)
{
    ahv_gic_destruct(object);
    state.api.object_delete(object, OBJECT_BYTES);
}

int32_t ahv_gic_unsupported(void *object)
{
    (void)object;
    return UNSUPPORTED;
}

void ahv_gic_unexpected(void *object)
{
    (void)object;
    state.api.panic("AppleHV GIC: no peripheral interrupt is supported");
    for (;;) __asm__ volatile("" ::: "memory");
}

int32_t ahv_gic_register(void *object, void *consumer, int source,
                         void *target, GicAction action, void *refcon)
{
    if (!action || !valid_request(object, consumer, source)) return UNSUPPORTED;
    return state.api.base_register_interrupt(object, consumer, source,
                                              target, action, refcon);
}

int32_t ahv_gic_unregister(void *object, void *consumer, int source)
{
    if (!valid_request(object, consumer, source)) return UNSUPPORTED;
    return state.api.base_unregister_interrupt(object, consumer, source);
}

int32_t ahv_gic_get_type(void *object, void *consumer, int source, int *type)
{
    if (!type || !valid_request(object, consumer, source)) return UNSUPPORTED;
    return state.api.base_get_interrupt_type(object, consumer, source, type);
}

int32_t ahv_gic_hard_enable(void *object, long vector, XnuVector *entry)
{
    if (object != state.object || vector != AHV_GIC_MMC2_ID ||
        entry != &state.vectors[AHV_GIC_MMC2_ID]) return UNSUPPORTED;
    return ahv_gic_mmc2_enable(&state.view, read32, write32, 0) ? 0 :
           UNSUPPORTED;
}

int32_t ahv_gic_hard_disable(void *object, long vector, XnuVector *entry)
{
    if (object != state.object || vector != AHV_GIC_MMC2_ID ||
        entry != &state.vectors[AHV_GIC_MMC2_ID]) return UNSUPPORTED;
    ahv_gic_mmc2_disable(&state.view, write32, 0);
    return 0;
}

int32_t ahv_gic_enable(void *object, void *consumer, int source)
{
    if (!valid_request(object, consumer, source)) return UNSUPPORTED;
    int32_t status = state.api.base_enable_interrupt(object, consumer, source);
    if (status) return status;
    if (read32(0, state.view.distributor, AHV_GICD_ISENABLER2) &
        (1u << (AHV_GIC_MMC2_ID % 32u))) return 0;
    state.api.base_disable_interrupt(object, consumer, source);
    ahv_gic_mmc2_disable(&state.view, write32, 0);
    return UNSUPPORTED;
}

int32_t ahv_gic_disable(void *object, void *consumer, int source)
{
    if (!valid_request(object, consumer, source)) return UNSUPPORTED;
    int32_t status = state.api.base_disable_interrupt(object, consumer, source);
    ahv_gic_mmc2_disable(&state.view, write32, 0);
    return status;
}

int ahv_gic_dispatch_mmc2(uint32_t full_iar)
{
    if ((full_iar & 1023u) != AHV_GIC_MMC2_ID || state.phase != 2 ||
        !state.object) return 1;
    XnuVector *vector = &state.vectors[AHV_GIC_MMC2_ID];
    if (!vector->registered || vector->disabled || !vector->action ||
        !vector->consumer) return 1;
    vector->active = 1;
#if defined(__arm__)
    __asm__ volatile("dmb sy" ::: "memory");
#endif
    vector->action(vector->target, vector->refcon, vector->consumer,
                   vector->source);
#if defined(__arm__)
    __asm__ volatile("dmb sy" ::: "memory");
#endif
    if (vector->disabled) ahv_gic_mmc2_disable(&state.view, write32, 0);
    vector->active = 0;
    state.last_iar = full_iar;
    state.delivered++;
    state.api.write32(state.view.cpu_interface, AHV_GICC_EOIR, full_iar);
#if defined(__arm__)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    return 0;
}

int ahv_gic_start(void *object, void *provider)
{
    if (state.phase != 1 || provider != state.api.provider ||
        !state.api.object_start(object, provider)) return 0;
    XnuVector *vector = &state.vectors[AHV_GIC_MMC2_ID];
    vector->lock = state.api.lock_alloc();
    if (!vector->lock) return 0;
    *(XnuVector **)((uint8_t *)object + 0x50u) = state.vectors;
    state.object = object;
    if (!ahv_gic_mmc2_prepare(&state.view, read32, write32, 0)) {
        state.api.lock_free(vector->lock);
        vector->lock = 0;
        state.object = 0;
        return 0;
    }
    if (!state.api.publish_controller(state.api.controller_symbol, object)) {
        ahv_gic_mmc2_disable(&state.view, write32, 0);
        state.api.lock_free(vector->lock);
        vector->lock = 0;
        state.object = 0;
        return 0;
    }
    state.phase = 2;
    state.api.register_service(object, 0);
    state.api.log("AppleHV GIC: named controller published; MMC2 ID94 only typer=%x\n",
                  state.view.typer);
    return 1;
}

int ahv_gic_provider_bootstrap(const AhvGicProviderBindings *bindings)
{
#if UINTPTR_MAX != UINT32_MAX
    (void)bindings;
    return 0; /* The original object layout is AArch32 only. */
#else
    if (state.phase || !bindings || !bindings->object_vtable ||
        !bindings->meta_vtable || !bindings->parent_meta ||
        !bindings->pre_load || !bindings->post_load ||
        !bindings->meta_construct || !bindings->meta_destruct ||
        !bindings->meta_lookup || !bindings->instance_constructed ||
        !bindings->object_alloc || !bindings->object_delete ||
        !bindings->object_construct || !bindings->object_destruct ||
        !bindings->object_init || !bindings->object_start ||
        !bindings->object_release || !bindings->attach ||
        !bindings->register_service || !bindings->is_arm_io_provider ||
        !bindings->symbol_cstring || !bindings->publish_controller ||
        !bindings->map_io || !bindings->read32 || !bindings->provider ||
        !bindings->write32 || !bindings->lock_alloc ||
        !bindings->lock_free || !bindings->resolve_vector ||
        !bindings->base_register_interrupt ||
        !bindings->base_unregister_interrupt ||
        !bindings->base_get_interrupt_type ||
        !bindings->base_enable_interrupt ||
        !bindings->base_disable_interrupt ||
        !bindings->controller_symbol || !bindings->log || !bindings->panic ||
        !valid_controller_name(bindings->expected_controller_name) ||
        !same_string(bindings->symbol_cstring(bindings->controller_symbol),
                     bindings->expected_controller_name) ||
        !bindings->is_arm_io_provider(bindings->provider) ||
        bindings->meta_lookup("IOInterruptController") !=
            bindings->parent_meta) return 0;

    const unsigned char *source = (const unsigned char *)bindings;
    volatile unsigned char *destination = (volatile unsigned char *)&state.api;
    for (unsigned i = 0; i < sizeof(state.api); i++) destination[i] = source[i];
    if (!ahv_gic_probe(&state.view, map_io, read32, 0)) return 0;
    for (unsigned i = 0; i < OBJECT_WORDS; i++)
        state.object_table[i] = state.api.object_vtable[i];
    for (unsigned i = 0; i < META_TABLE_WORDS; i++)
        state.meta_table[i] = state.api.meta_vtable[i];
    SET(state.meta_table, 0x08, meta_destruct);
    SET(state.meta_table, 0x0c, meta_destruct);
    SET(state.meta_table, 0x4c, alloc);
    SET(state.object_table, 0x08, destruct);
    SET(state.object_table, 0x0c, delete);
    SET(state.object_table, 0x24, get_meta);
    SET(state.object_table, 0x174, start);
    SET(state.object_table, 0x34c, register);
    SET(state.object_table, 0x350, unregister);
    SET(state.object_table, 0x354, get_type);
    SET(state.object_table, 0x358, enable);
    SET(state.object_table, 0x35c, disable);
    SET(state.object_table, 0x360, unsupported);
    SET(state.object_table, 0x368, unexpected);
    SET(state.object_table, 0x378, hard_disable);
    SET(state.object_table, 0x37c, hard_enable);

    void *handle = state.api.pre_load("org.applehv.A64GIC");
    if (!handle) return 0;
    state.api.meta_construct(state.meta, class_name,
                             state.api.parent_meta, OBJECT_BYTES);
    state.meta[0] = (uintptr_t)state.meta_table;
    if (state.api.post_load(handle) ||
        state.api.meta_lookup(class_name) != state.meta ||
        state.meta[2] != (uintptr_t)state.api.parent_meta) return 0;
    state.phase = 1;
    void *object = ahv_gic_alloc(state.meta);
    if (!object) return 0;
    if (((void *(*)(void *))state.object_table[0x24u / 4u])(object) != state.meta ||
        state.meta[5] != 1 || !state.api.object_init(object, 0) ||
        !state.api.attach(object, state.api.provider) ||
        !ahv_gic_start(object, state.api.provider)) {
        state.api.object_release(object);
        return 0;
    }
    return 1;
#endif
}
