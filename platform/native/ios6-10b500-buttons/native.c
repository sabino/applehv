/* SPDX-License-Identifier: MIT
 * Original exact-10B500 TWO virtual P/H input frontend. Software timer/workloop
 * delivery from the existing QEMU bridge; no Samsung GPIO or physical IRQ.
 */
#include "frontend.h"
#include <stddef.h>
extern uintptr_t xnu_io_map(uintptr_t, uintptr_t);
extern int xnu_hid_handle_start(void *, void *);
extern void xnu_hid_stop(void *, void *), xnu_buttons_original_free(void *);
extern void xnu_buttons_power_setup(void *, void *);
extern int xnu_hid_handle_open(void *, void *, uint32_t, void *);
extern void xnu_hid_handle_close(void *, void *, uint32_t);
extern void *xnu_workloop(void), *xnu_timer(void *, void (*)(void *, void *));
extern int32_t xnu_add_source(void *, void *), xnu_remove_source(void *, void *);
extern void xnu_close_gate(void *), xnu_open_gate(void *);
extern int32_t xnu_timeout_us(void *, uint32_t);
extern void xnu_cancel_timeout(void *), xnu_timer_enable(void *);
extern void xnu_release(void *), xnu_buttons_update(void *, uint32_t, uint32_t);
extern int xnu_set_bytes(void *, const char *, const void *, uint32_t);
extern void xnu_log(const char *, ...);
extern void xnu_panic(const char *, ...) __attribute__((noreturn));
extern uintptr_t xnu_buttons_vtable[], xnu_buttons_names[];
static struct {
    Ios6ButtonsState state;
    uintptr_t table[239];
    volatile uint32_t *bridge;
    void *loop, *poll_timer, *read_timer;
    uint32_t attached;
} ctx;
static void barrier(void)
{
#ifndef AHV_IOS6_BUTTONS_HOST_TEST
    __asm__ volatile("dmb sy" ::: "memory");
#endif
}
static uintptr_t *words(void *o) { return o; }
static void fatal(void) { xnu_panic("AHV virtual Buttons: unowned source/lifecycle"); }
static int snapshot(void *o, uint32_t *mask, uint32_t *counter)
{
    (void)o;
    if (!ctx.bridge) return 0;
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t before = ctx.bridge[1];
        barrier();
        uint32_t m = ctx.bridge[0];
        barrier();
        uint32_t after = ctx.bridge[1];
        if (before == after) { *mask = m; *counter = after; return 1; }
    }
    return 0;
}
static int poll_after(void *o, uint32_t us)
{ (void)o; return ctx.poll_timer && !xnu_timeout_us(ctx.poll_timer, us); }
static int read_after(void *o, uint32_t us)
{ (void)o; return ctx.read_timer && !xnu_timeout_us(ctx.read_timer, us); }
static void cancel(void *o)
{
    (void)o;
    if (ctx.poll_timer) xnu_cancel_timeout(ctx.poll_timer);
    if (ctx.read_timer) xnu_cancel_timeout(ctx.read_timer);
}
static void emit(void *o, unsigned n, unsigned down)
{
    if (n >= 2) fatal();
    xnu_buttons_update(o, n, down);
    xnu_log("AHV virtual Buttons HID input=%u down=%u state=%u\n", n, down,
            (uint32_t)words(o)[0xf8/4]);
}
static const Ios6ButtonsOps ops = {snapshot, poll_after, read_after, cancel, emit};
static void polling(void *o, void *source)
{
    if (o != ctx.state.owner || source != ctx.poll_timer) return;
    if (!ios6_buttons_poll(&ctx.state, &ops, o)) fatal();
}
static void delayed(void *o, void *source)
{
    if (o != ctx.state.owner || source != ctx.read_timer) return;
    if (!ios6_buttons_read(&ctx.state, &ops, o)) fatal();
}
static void cleanup(void *o)
{
    if (o != ctx.state.owner) return;
    if (ctx.loop) xnu_close_gate(ctx.loop);
    ios6_buttons_quiesce(&ctx.state, &ops, o);
    if (ctx.attached & 1) xnu_remove_source(ctx.loop, ctx.poll_timer);
    if (ctx.attached & 2) xnu_remove_source(ctx.loop, ctx.read_timer);
    ctx.attached = 0;
    void *loop = ctx.loop;
    if (loop) xnu_open_gate(loop);
    if (ctx.poll_timer) xnu_release(ctx.poll_timer);
    if (ctx.read_timer) xnu_release(ctx.read_timer);
    ctx.poll_timer = ctx.read_timer = ctx.loop = 0;
    words(o)[0x70/4] = words(o)[0xf4/4] = 0;
    if (loop) xnu_release(loop);
    *(uintptr_t **)o = xnu_buttons_vtable;
}
static void stop(void *o, void *p) { cleanup(o); xnu_hid_stop(o, p); }
static void free_owner(void *o) { cleanup(o); xnu_buttons_original_free(o); }
static void destruct(void *o)
{ cleanup(o); ((void (*)(void *))xnu_buttons_vtable[0])(o); }
static void delete_owner(void *o)
{ cleanup(o); ((void (*)(void *))xnu_buttons_vtable[1])(o); }
static void *workloop(void *o) { return o == ctx.state.owner ? ctx.loop : 0; }
static void read_state(void *o)
{
    if (o != ctx.state.owner || !ctx.state.active || !ctx.state.enabled) return;
    uint32_t mask, counter;
    if (!snapshot(o, &mask, &counter) || (mask & ~IOS6_BUTTONS_MASK)) fatal();
    for (unsigned i = 0; i < 2; ++i) emit(o, i, (mask >> i) & 1u);
}
static int open_owner(void *o, void *client, uint32_t options, void *arg)
{
    if (o != ctx.state.owner || !ctx.state.active) return 0;
    if (!xnu_hid_handle_open(o, client, options, arg)) return 0;
    xnu_close_gate(ctx.loop); words(o)[0xf8/4] = 0; read_state(o);
    xnu_open_gate(ctx.loop); return 1;
}
static void close_owner(void *o, void *client, uint32_t options)
{ if (o == ctx.state.owner && ctx.state.active) xnu_hid_handle_close(o, client, options); }
static uint32_t power(void *o, uint32_t on, void *device)
{
    (void)device;
    if (o != ctx.state.owner || on > 1) return 0xe00002bcu;
    xnu_close_gate(ctx.loop);
    int ok = ios6_buttons_enable(&ctx.state, &ops, o, on != 0);
    words(o)[0x128/4] = on != 0;
    xnu_open_gate(ctx.loop);
    return ok ? 0 : 0xe00002bcu;
}
int ios6_buttons_start(void *o, void *p)
{
    if (!o || !p || ctx.state.owner || *(uintptr_t **)o != xnu_buttons_vtable ||
        !xnu_buttons_names[0] || !xnu_buttons_names[1]) return 0;
    ctx.bridge = (volatile uint32_t *)xnu_io_map(0x0b000000, 8);
    if (!ios6_buttons_admit(&ctx.state, &ops, o)) return 0;
    for (unsigned i = 0; i < 239; ++i) ctx.table[i] = xnu_buttons_vtable[i];
    ctx.table[0] = (uintptr_t)destruct; ctx.table[1] = (uintptr_t)delete_owner;
    ctx.table[0x34/4] = (uintptr_t)free_owner;
    ctx.table[0x164/4] = (uintptr_t)stop;
    ctx.table[0x174/4] = (uintptr_t)open_owner;
    ctx.table[0x178/4] = (uintptr_t)close_owner;
    ctx.table[0x1c8/4] = (uintptr_t)workloop;
    ctx.table[0x2f8/4] = (uintptr_t)power;
    ctx.table[0x338/4] = (uintptr_t)ios6_buttons_start;
    ctx.table[0x3ac/4] = (uintptr_t)read_state;
    /* No physical/provider IRQ callbacks are installed. Reject accidental
     * stock IRQ entry rather than claim a registered GPIO source. */
    ctx.table[0x3b4/4] = (uintptr_t)fatal;
    ctx.table[0x3b8/4] = (uintptr_t)delayed;
    *(uintptr_t **)o = ctx.table;
    words(o)[0xfc/4] = 2; words(o)[0x100/4] = xnu_buttons_names[0];
    words(o)[0x104/4] = xnu_buttons_names[1];
    if (!xnu_set_bytes(o, "button-names", "hold\0menu\0", 10) ||
        !xnu_set_bytes(o, "AppleHVVirtualInputs", "P/H software timer", 19) ||
        !xnu_hid_handle_start(o, p)) goto fail;
    ctx.loop = xnu_workloop(); if (!ctx.loop) goto fail;
    words(o)[0x70/4] = (uintptr_t)ctx.loop;
    ctx.poll_timer = xnu_timer(o, polling); ctx.read_timer = xnu_timer(o, delayed);
    words(o)[0xf4/4] = (uintptr_t)ctx.read_timer;
    if (!ctx.poll_timer || !ctx.read_timer) goto fail;
    if (xnu_add_source(ctx.loop, ctx.poll_timer)) goto fail;
    ctx.attached |= 1;
    if (xnu_add_source(ctx.loop, ctx.read_timer)) goto fail;
    ctx.attached |= 2;
    xnu_timer_enable(ctx.poll_timer); xnu_timer_enable(ctx.read_timer);
    xnu_close_gate(ctx.loop);
    int ok = ios6_buttons_enable(&ctx.state, &ops, o, 1);
    words(o)[0x128/4] = 1;
    xnu_open_gate(ctx.loop);
    if (!ok) goto fail;
    xnu_buttons_power_setup(o, p);
    xnu_log("AHV virtual Buttons TWO P/H prepared; software timer, no GPIO IRQ\n");
    return 1;
fail:
    cleanup(o); return 0;
}
