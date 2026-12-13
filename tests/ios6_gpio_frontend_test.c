/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <string.h>
#include "frontend.h"

static int owner, provider, name, other;
static Ios6GpioState state;
static unsigned fail_at, step, installed, function, hardware, published;
static void *registry;
static char order[32];
static unsigned cursor;

static void log_step(char c) { order[cursor++] = c; order[cursor] = 0; }
static int succeeds(void) { return ++step != fail_at; }
static int prepare(void *o, void *p, void **n)
{
    assert(o == &owner && p == &provider);
    hardware = 1;
    *n = &name;
    log_step('H');
    return succeeds();
}
static int install(void *o)
{
    assert(o == &owner && hardware);
    installed = 1;
    log_step('V');
    return succeeds();
}
static int publish_function(void *o, void *p)
{
    assert(o == &owner && p == &provider && installed);
    function = 1;
    log_step('F');
    return succeeds();
}
static void *lookup(void *n) { assert(n == &name); return registry; }
static void reg(void *n, void *o)
{
    assert(n == &name && o == &owner && function && installed);
    log_step('R');
    if (succeeds()) registry = o;
}
static void remove_function(void *o)
{
    assert(o == &owner && state.phase == 0);
    function = 0;
    log_step('f');
}
static void remove_controller(void *n, void *o)
{
    assert(n == &name && o == &owner && state.phase == 0);
    if (registry == o) registry = 0;
    log_step('r');
}
static void restore_hardware(void *o)
{
    assert(o == &owner && state.phase == 0);
    hardware = 0;
    log_step('h');
}
static void restore_frontend(void *o)
{
    assert(o == &owner && state.phase == 0 && !function);
    installed = 0;
    log_step('v');
}
static void service(void *o)
{
    assert(o == &owner && state.phase == 2 && registry == o && function && installed);
    published++;
    log_step('S');
}
static const Ios6GpioOps ops = {prepare, install, publish_function, lookup,
    reg, remove_function, remove_controller, restore_hardware, restore_frontend, service};

static void reset(void)
{
    memset(&state, 0, sizeof(state));
    fail_at = step = installed = function = hardware = published = cursor = 0;
    registry = 0;
    order[0] = 0;
}

int main(void)
{
    /* Every partial start releases precisely what may have been touched, and
     * nothing becomes service-visible until publication is verified. */
    const char *expected[] = {"Hh", "HVhv", "HVFfhv", "HVFRfrhv"};
    for (unsigned failure = 1; failure <= 4; ++failure) {
        reset();
        fail_at = failure;
        assert(!ios6_gpio_prepare(&state, &ops, &owner, &provider));
        assert(!state.owner && !state.resources && !state.phase && !registry);
        assert(!installed && !function && !hardware && !published);
        assert(strcmp(order, expected[failure - 1]) == 0);
    }
    reset();
    assert(ios6_gpio_prepare(&state, &ops, &owner, &provider));
    assert(strcmp(order, "HVFRS") == 0 && state.phase == 2);
    unsigned before = step;
    assert(!ios6_gpio_prepare(&state, &ops, &other, &provider));
    assert(step == before && registry == &owner);
    ios6_gpio_cleanup(&state, &ops, &other);
    assert(registry == &owner && installed);
    ios6_gpio_cleanup(&state, &ops, &owner);
    assert(strcmp(order, "HVFRSfrhv") == 0 && !state.owner && !registry);
    unsigned cleanup_cursor = cursor;
    ios6_gpio_cleanup(&state, &ops, &owner);
    assert(cursor == cleanup_cursor); /* stop then free cannot double-remove */

    reset();
    registry = &other;
    assert(!ios6_gpio_prepare(&state, &ops, &owner, &provider));
    assert(registry == &other && strcmp(order, "Hh") == 0);

    reset();
    assert(!ios6_gpio_prepare(&state, &ops, 0, &provider));
    assert(!ios6_gpio_prepare(&state, &ops, &owner, 0));
    assert(!step && !cursor);

    void *out = &other;
    assert(ios6_gpio_create(&name, &name, &out) == IOS6_GPIO_ERROR);
    assert(out == 0);
    assert(ios6_gpio_create(&name, &name, 0) == IOS6_GPIO_ERROR);
    out = &other;
    assert(ios6_gpio_create(&other, &name, &out) == IOS6_GPIO_UNSUPPORTED);
    assert(out == &other); /* unknown platform ABI must not touch argument 4 */
    assert(ios6_gpio_create(0, 0, &out) == IOS6_GPIO_UNSUPPORTED);
    assert(out == &other);
    return 0;
}
