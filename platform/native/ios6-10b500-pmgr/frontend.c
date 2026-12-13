/* SPDX-License-Identifier: MIT */
#include "frontend.h"

enum { TABLE = 1, FUNCTION = 2 };

int ios6_pmgr_cleanup(Ios6PmgrState *s, const Ios6PmgrOps *ops, void *owner)
{
    if (!owner || s->owner != owner) return 1;
    if (s->functions || s->setups) return 0;
    s->phase = 0;
    if (s->resources & FUNCTION) ops->remove_function(owner);
    if (s->resources & TABLE) ops->restore_frontend(owner);
    s->resources = 0;
    s->owner = s->provider = s->cpu_node = 0;
    return 1;
}

int ios6_pmgr_prepare(Ios6PmgrState *s, const Ios6PmgrOps *ops,
                      void *owner, void *provider)
{
    if (!owner || !provider || s->owner) return 0;
    s->owner = owner;
    s->provider = provider;
    s->phase = 1;
    if (!ops->prepare(owner, provider)) goto fail;
    s->resources = TABLE;
    if (!ops->install(owner)) goto fail;
    s->resources |= FUNCTION;
    if (!ops->publish_function(owner, provider)) goto fail;
    s->phase = 2;
    ops->publish_service(owner);
    return 1;
fail:
    (void)ios6_pmgr_cleanup(s, ops, owner);
    return 0;
}

int32_t ios6_pmgr_create(Ios6PmgrState *s, void *symbol, void *creation,
                         void *node, int admitted, uint32_t parent,
                         uint32_t tag, void **out, void *(*allocate)(void))
{
    if (!creation || symbol != creation) return IOS6_PMGR_UNSUPPORTED;
    if (out) *out = 0;
    /* Never return Unsupported for rejected creation: stock constructs a
     * generic function that could forward into an uninitialized controller. */
    if (!out || !node || !admitted || s->phase != 2 ||
        parent != IOS6_PMGR_PARENT || tag != IOS6_PMGR_CPU_TAG ||
        (s->cpu_node && s->cpu_node != node)) return IOS6_PMGR_ERROR;
    void *object = allocate();
    if (!object) return IOS6_PMGR_ERROR;
    s->cpu_node = node;
    ++s->functions;
    *out = object;
    return 0;
}

int32_t ios6_pmgr_cpu_setup(Ios6PmgrState *s, uint32_t core,
                           uint32_t *info, uint32_t callback_destination)
{
    if (!info || !callback_destination || core || s->phase != 2 ||
        !s->functions) return IOS6_PMGR_ERROR;
    /* Stock CPU start replaces its own notification/query wrappers. Leave
     * unrelated info words intact; provide a stable kernel-callback target.
     * Zero here is the preexisting default with no extra PMGR power-state
     * latency; it is not a measurement of architectural WFI latency. */
    info[0x1c / 4] = callback_destination;
    info[0x28 / 4] = 0;
    info[0x2c / 4] = 0;
    info[0x30 / 4] = 0;
    ++s->setups;
    return 0;
}

int32_t ios6_pmgr_interval(Ios6PmgrState *s, uint32_t core,
                          uint32_t operation, uint64_t *interval)
{
    if (interval) *interval = 0;
    if (!interval || core || operation > 2 || s->phase != 2 || !s->setups)
        return IOS6_PMGR_ERROR;
    if (operation == 0) ++s->exits;
    else if (operation == 1) ++s->entries;
    else ++s->queries;
    /* Genuine notification/policy: no additional management deadline. Stock
     * XNU, not this callback, performs WFI and maintains ordinary timers. */
    return 0;
}

void ios6_pmgr_fill_table(uintptr_t *table, const uintptr_t *original,
                         const Ios6PmgrSlots *slots)
{
    for (unsigned i = 0; i < IOS6_PMGR_TABLE_WORDS; ++i) table[i] = original[i];
    table[0] = slots->destruct;
    table[1] = slots->delete_owner;
    table[0x34 / 4] = slots->free_owner;
    table[0x160 / 4] = slots->start;
    table[0x164 / 4] = slots->stop;
    table[0x1e0 / 4] = slots->platform;
    /* Unknown signatures never return a guessed rate/status/register value.
     * A noreturn demand trap is valid regardless of the missing return ABI. */
    for (unsigned offset = 0x338; offset <= 0x44c; offset += 4)
        table[offset / 4] = slots->unexpected;
    table[0x374 / 4] = slots->setup;
    table[0x3e0 / 4] = slots->notify;
    table[0x3e8 / 4] = slots->query;
}
