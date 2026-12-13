/* SPDX-License-Identifier: MIT */
#include "frontend.h"

int ios6_buttons_input(unsigned input, uint32_t mask, uint32_t *value)
{
    if (input >= 2 || (mask & ~IOS6_BUTTONS_MASK) || !value) return 0;
    *value = (mask >> input) & 1u;
    return 1;
}
static int sample(const Ios6ButtonsOps *a, void *o, uint32_t *m, uint32_t *c)
{
    return a->snapshot(o, m, c) && !(*m & ~IOS6_BUTTONS_MASK);
}
int ios6_buttons_admit(Ios6ButtonsState *s, const Ios6ButtonsOps *a, void *o)
{
    uint32_t mask, counter;
    if (!o || s->owner || !sample(a, o, &mask, &counter)) return 0;
    s->owner = o; s->active = 1; s->counter = counter;
    ++s->generation;
    return 1;
}
int ios6_buttons_enable(Ios6ButtonsState *s, const Ios6ButtonsOps *a, void *o, int on)
{
    if (s->owner != o || !s->active) return 0;
    s->enabled = 0; s->pending = 0; ++s->generation;
    a->cancel(o);
    if (!on) return 1;
    uint32_t mask, counter;
    if (!sample(a, o, &mask, &counter)) return 0;
    s->counter = counter; s->enabled = 1;
    if (!a->read_after(o, IOS6_BUTTONS_DELAY_US) ||
        !a->poll_after(o, IOS6_BUTTONS_POLL_US)) {
        s->enabled = 0; a->cancel(o); return 0;
    }
    s->pending = 1;
    return 1;
}
int ios6_buttons_poll(Ios6ButtonsState *s, const Ios6ButtonsOps *a, void *o)
{
    if (s->owner != o || !s->active || !s->enabled) return 1;
    uint32_t mask, counter;
    if (!sample(a, o, &mask, &counter)) return 0;
    if (counter != s->counter) {
        s->counter = counter; ++s->notifications;
        if (!a->read_after(o, IOS6_BUTTONS_DELAY_US)) return 0;
        s->pending = 1;
    }
    return a->poll_after(o, IOS6_BUTTONS_POLL_US);
}
int ios6_buttons_read(Ios6ButtonsState *s, const Ios6ButtonsOps *a, void *o)
{
    if (s->owner != o || !s->active || !s->enabled || !s->pending) return 1;
    uint32_t mask, counter;
    if (!sample(a, o, &mask, &counter)) return 0;
    /* A newer modeled transition restarts the stock 14ms settling boundary. */
    if (counter != s->counter) {
        s->counter = counter; ++s->notifications;
        return a->read_after(o, IOS6_BUTTONS_DELAY_US);
    }
    s->pending = 0; ++s->reads;
    uint32_t generation = s->generation;
    for (unsigned n = 0; n < 2; ++n) {
        if (s->owner != o || !s->active || !s->enabled || s->generation != generation) break;
        a->emit(o, n, (mask >> n) & 1u);
    }
    return 1;
}
void ios6_buttons_quiesce(Ios6ButtonsState *s, const Ios6ButtonsOps *a, void *o)
{
    if (!o || s->owner != o) return;
    s->active = 0; s->enabled = 0; s->pending = 0; ++s->generation;
    a->cancel(o);
    s->owner = 0;
}
