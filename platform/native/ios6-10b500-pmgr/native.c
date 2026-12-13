/* SPDX-License-Identifier: MIT
 * Exact-10B500 partial original provider: CPU policy only, no hardware state
 * impersonation. Every unadmitted performance method terminates explicitly.
 */
#include "frontend.h"

extern int xnu_base_start(void *, void *);
extern void xnu_base_stop(void *, void *), xnu_base_free(void *);
extern void *xnu_safe_cast(void *, void *), *xnu_idle_allocate(void);
extern void xnu_register_function(void *, void *);
extern void xnu_register_service(void *, uint32_t);
extern void xnu_remove_property(void *, const char *);
extern void xnu_log(const char *, ...);
extern void xnu_panic(const char *, ...) __attribute__((noreturn));
extern uintptr_t xnu_original_vtable[];
extern uint8_t xnu_osdata_meta[], xnu_ossymbol_meta[], xnu_ioregentry_meta[];
extern void *xnu_creation_symbol;

static struct {
    Ios6PmgrState state;
    uintptr_t table[IOS6_PMGR_TABLE_WORDS];
    uintptr_t deadline_callback;
    uint32_t logged;
} ctx;

static void unexpected(void *owner) __attribute__((noreturn));
static int install(void *owner);

static void *get(void *o, const char *name)
{
    uintptr_t *v = *(uintptr_t **)o;
    return ((void *(*)(void *, const char *))v[0x88 / 4])(o, name);
}
static const uint8_t *data_bytes(void *o, uint32_t expected)
{
    o = xnu_safe_cast(o, xnu_osdata_meta);
    if (!o) return 0;
    uintptr_t *v = *(uintptr_t **)o;
    uint32_t size = ((uint32_t (*)(void *))v[0x4c / 4])(o);
    if (size != expected) return 0;
    return ((const uint8_t *(*)(void *))v[0x68 / 4])(o);
}
static int string_equal(const char *a, const char *b)
{
    if (!a) return 0;
    while (*a == *b) { if (!*b) return 1; ++a; ++b; }
    return 0;
}
static const char *symbol_text(void *o)
{
    o = xnu_safe_cast(o, xnu_ossymbol_meta);
    if (!o) return 0;
    uintptr_t *v = *(uintptr_t **)o;
    return ((const char *(*)(void *))v[0x50 / 4])(o);
}
static int node_name(void *o, const char *name)
{
    o = xnu_safe_cast(o, xnu_ioregentry_meta);
    if (!o) return 0;
    const uint8_t *n = data_bytes(get(o, "name"), 5);
    if (!n) return 0;
    for (unsigned i = 0; i < 5; ++i) if (n[i] != (uint8_t)name[i]) return 0;
    return 1;
}
static int prepare(void *owner, void *provider)
{
    return *(uintptr_t **)owner == xnu_original_vtable && node_name(provider, "pmgr");
}
static int publish_function(void *owner, void *provider)
{
    xnu_register_function(provider, owner);
    return get(owner, "IOFunctionParent0F000000") != 0;
}
static void remove_function(void *owner)
{
    xnu_remove_property(owner, "IOFunctionParent0F000000");
}
static void restore_frontend(void *owner)
{
    *(uintptr_t **)owner = xnu_original_vtable;
}
static void publish_service(void *owner)
{
    xnu_log("AHV PMGR partial CPU policy published; hardware management absent\n");
    xnu_register_service(owner, 2);
}
static const Ios6PmgrOps ops = {prepare, install, publish_function,
    remove_function, restore_frontend, publish_service};

int ios6_pmgr_start(void *owner, void *provider)
{
    if (!owner || !provider || ctx.state.owner ||
        *(uintptr_t **)owner != xnu_original_vtable) return 0;
    if (!xnu_base_start(owner, provider)) return 0;
    return ios6_pmgr_prepare(&ctx.state, &ops, owner, provider);
}
static void cleanup(void *owner)
{
    if (!ios6_pmgr_cleanup(&ctx.state, &ops, owner))
        xnu_panic("AHV PMGR: boot-lifetime CPU function cannot unload");
}
static void stop(void *owner, void *provider)
{
    cleanup(owner);
    xnu_base_stop(owner, provider);
}
static void free_owner(void *owner)
{
    cleanup(owner);
    xnu_base_free(owner);
}
static void destruct(void *owner)
{
    cleanup(owner);
    ((void (*)(void *))xnu_original_vtable[0])(owner);
}
static void delete_owner(void *owner)
{
    cleanup(owner);
    ((void (*)(void *))xnu_original_vtable[1])(owner);
}
static int32_t platform_function(void *owner, void *symbol, int wait,
                                 void *node, void *name, void *raw, void *output)
{
    (void)wait;
    if (symbol != xnu_creation_symbol) return IOS6_PMGR_UNSUPPORTED;
    if (output) *(void **)output = 0;
    const char *text = symbol_text(name);
    const uint32_t *record = (const uint32_t *)data_bytes(raw, 8);
    int admitted = owner == ctx.state.owner && node_name(node, "cpu0") &&
        string_equal(text, "function-cpu_idle");
    const uint32_t *reg = admitted ? (const uint32_t *)data_bytes(get(node, "reg"), 4) : 0;
    admitted = admitted && reg && *reg == 0;
    uint32_t parent = record ? record[0] : 0, tag = record ? record[1] : 0;
    int32_t result = ios6_pmgr_create(&ctx.state, symbol, xnu_creation_symbol,
        node, admitted, parent, tag, output, xnu_idle_allocate);
    if (ctx.logged++ < 16)
        xnu_log("AHV PMGR function %s tag=%08x result=%08x\n",
                text ? text : "(untyped)", tag, (uint32_t)result);
    return result;
}
static int32_t cpu_setup(void *owner, uint32_t core, uint32_t *info)
{
    if (owner != ctx.state.owner) return IOS6_PMGR_ERROR;
    int32_t result = ios6_pmgr_cpu_setup(&ctx.state, core, info,
                                        (uint32_t)(uintptr_t)&ctx.deadline_callback);
    xnu_log("AHV PMGR CPU setup core=%u result=%08x extra-policy-latency=0\n",
            core, (uint32_t)result);
    return result;
}
static int32_t notify(void *owner, uint32_t core, uint32_t event, uint64_t *out)
{
    if (owner != ctx.state.owner) return IOS6_PMGR_ERROR;
    return ios6_pmgr_interval(&ctx.state, core, event, out);
}
static int32_t query(void *owner, uint32_t core, uint64_t *out)
{
    if (owner != ctx.state.owner) return IOS6_PMGR_ERROR;
    return ios6_pmgr_interval(&ctx.state, core, 2, out);
}
static void unexpected(void *owner)
{
    (void)owner;
    xnu_panic("AHV PMGR: unadmitted performance operation, caller=%p",
              __builtin_return_address(0));
}
static int install(void *owner)
{
    const Ios6PmgrSlots slots = {(uintptr_t)ios6_pmgr_start, (uintptr_t)stop,
        (uintptr_t)free_owner, (uintptr_t)destruct, (uintptr_t)delete_owner,
        (uintptr_t)platform_function, (uintptr_t)cpu_setup, (uintptr_t)notify,
        (uintptr_t)query, (uintptr_t)unexpected};
    ios6_pmgr_fill_table(ctx.table, xnu_original_vtable, &slots);
    *(uintptr_t **)owner = ctx.table;
    return 1;
}
