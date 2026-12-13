/* SPDX-License-Identifier: MIT
 * Original exact-10B500 frontend. No Samsung register or legacy pin is modeled.
 * Static table/context live for the kernel lifetime; no IRQ vector is admitted.
 */
#include "frontend.h"
#include "a64_pio.h"

extern uintptr_t xnu_io_map(uintptr_t, uintptr_t);
extern int xnu_base_start(void *, void *);
extern void xnu_base_stop(void *, void *), xnu_base_free(void *);
extern void *xnu_safe_cast(void *, void *);
extern void xnu_lock(void *), xnu_unlock(void *);
extern void *xnu_dict_get(void *, void *);
extern void xnu_dict_remove(void *, void *);
extern void *xnu_get_platform(void);
extern int32_t xnu_register_controller(void *, void *, void *);
extern void xnu_register_service(void *, uint32_t);
extern void xnu_remove_property(void *, const char *);
extern void xnu_register_function(void *, void *);
extern void xnu_log(const char *, ...);
extern void xnu_panic(const char *, ...) __attribute__((noreturn));
extern uintptr_t xnu_original_vtable[], xnu_controller_registry[];
/* gMetaClass is the initialized object. Stock metaClass is a const pointer to
 * it; its indirect-import sequence has two loads, not a gMetaClass dereference. */
extern uint8_t xnu_osdata_meta[], xnu_ossymbol_meta[];
extern void *xnu_creation_symbol;

static struct {
    Ios6GpioState state;
    uintptr_t table[225];
    uintptr_t mapped;
    uint32_t prior[3];
    uint32_t saved;
    uint32_t requests;
} ctx;
static void unexpected(void *owner) __attribute__((noreturn));

static void *get(void *o, const char *name)
{
    uintptr_t *v = *(uintptr_t **)o;
    return ((void *(*)(void *, const char *))v[0x88 / 4])(o, name);
}

static int word(void *provider, const char *name, uint32_t expected)
{
    void *data = xnu_safe_cast(get(provider, name), xnu_osdata_meta);
    if (!data) return 0;
    uintptr_t *v = *(uintptr_t **)data;
    uint32_t length = ((uint32_t (*)(void *))v[0x4c / 4])(data);
    uint32_t *p = ((uint32_t *(*)(void *))v[0x68 / 4])(data);
    return length == 4 && p && *p == expected;
}

static int read32(void *unused, uint32_t pa, uint32_t *out)
{
    (void)unused;
    *out = *(volatile uint32_t *)(ctx.mapped + pa - AHV_A64_PIO_BASE);
    return 0;
}
static int write32(void *unused, uint32_t pa, uint32_t value)
{
    (void)unused;
    *(volatile uint32_t *)(ctx.mapped + pa - AHV_A64_PIO_BASE) = value;
    __asm__ volatile("dsb sy" ::: "memory");
    return 0;
}

static int prepare(void *owner, void *provider, void **name)
{
    if (*(uintptr_t **)owner != xnu_original_vtable ||
        !word(provider, "#interrupt-groups", 7) ||
        !word(provider, "#gpio-ports", 46)) return 0;
    *name = xnu_safe_cast(get(provider, "InterruptControllerName"), xnu_ossymbol_meta);
    if (!*name) return 0;
    uintptr_t *v = *(uintptr_t **)*name;
    const char *n = ((const char *(*)(void *))v[0x50 / 4])(*name);
    static const char expected[] = "IOInterruptController0E000000";
    for (unsigned i = 0; i < sizeof(expected); ++i)
        if (!n || n[i] != expected[i]) return 0;
    if (!ctx.mapped) ctx.mapped = xnu_io_map(AHV_A64_PIO_BASE, 0x400);
    if (!ctx.mapped) return 0;
    const uint32_t offsets[3] = {0xfc, 0x100, 0x10c};
    for (unsigned i = 0; i < 3; ++i)
        ctx.prior[i] = *(volatile uint32_t *)(ctx.mapped + offsets[i]);
    ctx.saved = 1;
    AhvA64PioIo io = {0, read32, write32};
    uint8_t high = 2;
    if (ahv_a64_pio_configure_ph_input(&io, 4) ||
        ahv_a64_pio_configure_ph_reset_output(&io, 11, 1) ||
        ahv_a64_pio_read_ph_input(&io, 4, &high)) return 0;
    xnu_log("AHV GPIO native PIO verified PH4=%u PH11=1\n", high);
    return 1;
}

static void restore_hardware(void *unused)
{
    (void)unused;
    if (!ctx.saved) return;
    /* Return owned muxes to their inherited mode before restoring the latch.
     * Keep every unrelated bit at its current value. */
    const uint32_t offsets[3] = {0xfc, 0x100, 0x10c};
    const uint32_t masks[3] = {0xf0000, 0xf000, 1u << 11};
    for (unsigned i = 0; i < 3; ++i) {
        volatile uint32_t *p = (volatile uint32_t *)(ctx.mapped + offsets[i]);
        *p = (*p & ~masks[i]) | (ctx.prior[i] & masks[i]);
        __asm__ volatile("dsb sy" ::: "memory");
        if ((*p & masks[i]) != (ctx.prior[i] & masks[i])) unexpected(0);
    }
    __asm__ volatile("dsb sy" ::: "memory");
    ctx.saved = 0;
}

static void *lookup(void *name)
{
    xnu_lock((void *)xnu_controller_registry[1]);
    void *owner = xnu_dict_get((void *)xnu_controller_registry[0], name);
    xnu_unlock((void *)xnu_controller_registry[1]);
    return owner;
}
static void register_controller(void *name, void *owner)
{
    (void)xnu_register_controller(xnu_get_platform(), name, owner);
}
static void remove_controller(void *name, void *owner)
{
    xnu_lock((void *)xnu_controller_registry[1]);
    void *dict = (void *)xnu_controller_registry[0];
    if (xnu_dict_get(dict, name) == owner) xnu_dict_remove(dict, name);
    xnu_unlock((void *)xnu_controller_registry[1]);
}
static int publish_function(void *owner, void *provider)
{
    xnu_register_function(provider, owner);
    return get(owner, "IOFunctionParent0E000000") != 0;
}
static void remove_function(void *owner)
{
    xnu_remove_property(owner, "IOFunctionParent0E000000");
}
static void publish_service(void *owner)
{
    xnu_log("AHV GPIO named controller published\n");
    xnu_register_service(owner, 2);
}
static void restore_frontend(void *owner)
{
    *(uintptr_t **)owner = xnu_original_vtable;
}

static int install(void *owner);
static const Ios6GpioOps ops = {prepare, install, publish_function, lookup,
    register_controller, remove_function, remove_controller, restore_hardware,
    restore_frontend, publish_service};

int ios6_gpio_start(void *owner, void *provider)
{
    if (!owner || !provider || ctx.state.owner ||
        *(uintptr_t **)owner != xnu_original_vtable) return 0;
    if (!xnu_base_start(owner, provider)) return 0;
    return ios6_gpio_prepare(&ctx.state, &ops, owner, provider);
}
static void stop(void *owner, void *provider)
{
    ios6_gpio_cleanup(&ctx.state, &ops, owner);
    xnu_base_stop(owner, provider);
}
static void free_owner(void *owner)
{
    ios6_gpio_cleanup(&ctx.state, &ops, owner);
    xnu_base_free(owner);
}
static void destruct(void *owner)
{
    ios6_gpio_cleanup(&ctx.state, &ops, owner);
    ((void (*)(void *))xnu_original_vtable[0])(owner);
}
static void delete_owner(void *owner)
{
    ios6_gpio_cleanup(&ctx.state, &ops, owner);
    ((void (*)(void *))xnu_original_vtable[1])(owner);
}
static int32_t unsupported(void *owner)
{
    (void)owner;
    if (ctx.requests++ < 16) xnu_log("AHV GPIO interrupt request unsupported\n");
    return IOS6_GPIO_UNSUPPORTED;
}
static uintptr_t no_handler(void *owner)
{
    (void)owner;
    return 0;
}
static void unexpected(void *owner)
{
    (void)owner;
    xnu_panic("AHV GPIO: unmapped operation");
}
static int32_t platform_function(void *owner, void *symbol, int wait,
                                 void *p1, void *p2, void *p3, void *p4)
{
    (void)owner; (void)wait; (void)p1; (void)p3;
    if (symbol == xnu_creation_symbol && ctx.requests++ < 16) {
        void *name = xnu_safe_cast(p2, xnu_ossymbol_meta);
        const char *text = "(untyped)";
        if (name) {
            uintptr_t *v = *(uintptr_t **)name;
            text = ((const char *(*)(void *))v[0x50 / 4])(name);
        }
        xnu_log("AHV GPIO absent function %s result=e00002bc\n", text);
    }
    return ios6_gpio_create(symbol, xnu_creation_symbol, p4);
}

static int install(void *owner)
{
    for (unsigned i = 0; i < 225; ++i) ctx.table[i] = xnu_original_vtable[i];
    ctx.table[0] = (uintptr_t)destruct;
    ctx.table[1] = (uintptr_t)delete_owner;
    ctx.table[0x34 / 4] = (uintptr_t)free_owner;
    ctx.table[0x160 / 4] = (uintptr_t)ios6_gpio_start;
    ctx.table[0x164 / 4] = (uintptr_t)stop;
    ctx.table[0x1e0 / 4] = (uintptr_t)platform_function;
    for (unsigned offset = 0x338; offset <= 0x36c; offset += 4)
        ctx.table[offset / 4] = (uintptr_t)unsupported;
    ctx.table[0x350 / 4] = (uintptr_t)no_handler;
    ctx.table[0x354 / 4] = (uintptr_t)unexpected;
    ctx.table[0x358 / 4] = (uintptr_t)no_handler; /* bool false */
    /* Raw-vector primitives lack an IOReturn channel. They cannot truthfully
     * advertise an idle vector, successful initialization or register value. */
    for (unsigned offset = 0x35c; offset <= 0x380; offset += 4)
        ctx.table[offset / 4] = (uintptr_t)unexpected;
    *(uintptr_t **)owner = ctx.table;
    return 1;
}
