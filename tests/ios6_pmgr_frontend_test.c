/* SPDX-License-Identifier: MIT: original synthetic object/lifecycle fixture. */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "frontend.h"

static int owner, provider, node, other, symbol, function;
static int stage, fail_at, events[16], event_count, allocated;
static Ios6PmgrState state;
static void event(int value) { events[event_count++] = value; }
static int prepare(void *o, void *p)
{ assert(o == &owner && p == &provider); event(1); return ++stage != fail_at; }
static int install(void *o)
{ assert(o == &owner); event(2); return ++stage != fail_at; }
static int publish(void *o, void *p)
{ assert(o == &owner && p == &provider); event(3); return ++stage != fail_at; }
static void remove_function(void *o) { assert(o == &owner); event(4); }
static void restore(void *o) { assert(o == &owner); event(5); }
static void service(void *o) { assert(o == &owner && state.phase == 2); event(6); }
static const Ios6PmgrOps ops = {prepare, install, publish, remove_function, restore, service};
static void *allocate(void) { ++allocated; return &function; }
static void *allocation_failure(void) { ++allocated; return 0; }
static void reset(void)
{
    state = (Ios6PmgrState){0};
    stage = fail_at = event_count = allocated = 0;
}

static void lifecycle(void)
{
    for (int fail = 1; fail <= 3; ++fail) {
        reset(); fail_at = fail;
        assert(!ios6_pmgr_prepare(&state, &ops, &owner, &provider));
        assert(!state.owner && !state.phase && !state.resources);
        assert(events[0] == 1);
        if (fail == 2) assert(events[event_count - 1] == 5);
        if (fail == 3) assert(events[event_count - 2] == 4 && events[event_count - 1] == 5);
    }
    reset();
    assert(!ios6_pmgr_prepare(&state, &ops, 0, &provider));
    assert(!ios6_pmgr_prepare(&state, &ops, &owner, 0));
    assert(ios6_pmgr_prepare(&state, &ops, &owner, &provider));
    assert(event_count == 4 && events[3] == 6);
    assert(!ios6_pmgr_prepare(&state, &ops, &other, &provider));
    assert(ios6_pmgr_cleanup(&state, &ops, &other));
    assert(state.owner == &owner && event_count == 4);
    assert(ios6_pmgr_cleanup(&state, &ops, &owner));
    assert(!state.owner && events[4] == 4 && events[5] == 5);
}

static void creation_and_setup(void)
{
    reset(); assert(ios6_pmgr_prepare(&state, &ops, &owner, &provider));
    void *out = &other;
    assert(ios6_pmgr_create(&state, &symbol, &symbol, &node, 0,
        IOS6_PMGR_PARENT, IOS6_PMGR_CPU_TAG, &out, allocate) == IOS6_PMGR_ERROR);
    assert(!out && !allocated && !state.functions);
    out = &other;
    assert(ios6_pmgr_create(&state, &symbol, &symbol, &node, 1,
        IOS6_PMGR_PARENT, 0x636c6b47, &out, allocate) == IOS6_PMGR_ERROR);
    assert(!out && !allocated); /* Unsupported would trigger stock fallback. */
    assert(ios6_pmgr_create(&state, &symbol, &symbol, &node, 1,
        1, IOS6_PMGR_CPU_TAG, &out, allocate) == IOS6_PMGR_ERROR);
    assert(ios6_pmgr_create(&state, &symbol, &symbol, &node, 1,
        IOS6_PMGR_PARENT, IOS6_PMGR_CPU_TAG, 0, allocate) == IOS6_PMGR_ERROR);
    assert(ios6_pmgr_create(&state, &symbol, &symbol, &node, 1,
        IOS6_PMGR_PARENT, IOS6_PMGR_CPU_TAG, &out, allocation_failure) == IOS6_PMGR_ERROR);
    assert(!out && allocated == 1 && !state.cpu_node && !state.functions);
    assert(ios6_pmgr_create(&state, &symbol, &symbol, &node, 1,
        IOS6_PMGR_PARENT, IOS6_PMGR_CPU_TAG, &out, allocate) == 0);
    assert(out == &function && allocated == 2 && state.functions == 1);
    assert(state.cpu_node == &node);
    assert(ios6_pmgr_create(&state, &symbol, &symbol, &other, 1,
        IOS6_PMGR_PARENT, IOS6_PMGR_CPU_TAG, &out, allocate) == IOS6_PMGR_ERROR);
    assert(!out && allocated == 2);
    assert(!ios6_pmgr_cleanup(&state, &ops, &owner));
    assert(state.owner == &owner && state.phase == 2 && state.resources);
    uint32_t info[13];
    for (unsigned i = 0; i < 13; ++i) info[i] = 0x91910000 + i;
    assert(ios6_pmgr_cpu_setup(&state, 1, info, 0x81001400) == IOS6_PMGR_ERROR);
    assert(ios6_pmgr_cpu_setup(&state, 0, 0, 0x81001400) == IOS6_PMGR_ERROR);
    assert(ios6_pmgr_cpu_setup(&state, 0, info, 0) == IOS6_PMGR_ERROR);
    assert(!state.setups);
    assert(ios6_pmgr_cpu_setup(&state, 0, info, 0x81001400) == 0);
    for (unsigned i = 0; i < 13; ++i) {
        uint32_t expected = i == 7 ? 0x81001400 : i >= 10 ? 0 : 0x91910000 + i;
        assert(info[i] == expected);
    }
    assert(!ios6_pmgr_cleanup(&state, &ops, &owner));
    assert(state.setups == 1 && info[7] == 0x81001400);
    for (unsigned op = 0; op <= 2; ++op) {
        uint64_t interval = UINT64_MAX;
        assert(ios6_pmgr_interval(&state, 0, op, &interval) == 0);
        assert(interval == 0); /* Both halves must be written. */
    }
    assert(state.entries == 1 && state.exits == 1 && state.queries == 1);
    uint64_t interval = UINT64_MAX;
    assert(ios6_pmgr_interval(&state, 1, 1, &interval) == IOS6_PMGR_ERROR && !interval);
    assert(ios6_pmgr_interval(&state, 0, 3, &interval) == IOS6_PMGR_ERROR);
    assert(ios6_pmgr_interval(&state, 0, 1, 0) == IOS6_PMGR_ERROR);
    state.phase = 0;
    assert(ios6_pmgr_interval(&state, 0, 1, &interval) == IOS6_PMGR_ERROR);
}

static void closure(void)
{
    uintptr_t original[IOS6_PMGR_TABLE_WORDS], table[IOS6_PMGR_TABLE_WORDS];
    for (unsigned i = 0; i < IOS6_PMGR_TABLE_WORDS; ++i) original[i] = 0x50500000 + i;
    Ios6PmgrSlots slots = {11,12,13,14,15,16,17,18,19,20};
    ios6_pmgr_fill_table(table, original, &slots);
    for (unsigned i = 0; i < IOS6_PMGR_TABLE_WORDS; ++i) {
        unsigned off = 4 * i;
        uintptr_t expected = original[i];
        if (off >= 0x338 && off <= 0x44c) expected = 20;
        switch (off) {
        case 0: expected = 14; break;
        case 4: expected = 15; break;
        case 0x34: expected = 13; break;
        case 0x160: expected = 11; break;
        case 0x164: expected = 12; break;
        case 0x1e0: expected = 16; break;
        case 0x374: expected = 17; break;
        case 0x3e0: expected = 18; break;
        case 0x3e8: expected = 19; break;
        }
        assert(table[i] == expected);
    }
    assert(table[0x1c / 4] == original[0x1c / 4]); /* Class identity remains stock. */
}

int main(void)
{
    lifecycle(); creation_and_setup(); closure(); return 0;
}
