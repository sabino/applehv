/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_IOS6_PMGR_FRONTEND_H
#define APPLEHV_IOS6_PMGR_FRONTEND_H
#include <stdint.h>

#define IOS6_PMGR_ERROR ((int32_t)0xe00002bcu)
#define IOS6_PMGR_UNSUPPORTED ((int32_t)0xe00002c7u)
#define IOS6_PMGR_TABLE_WORDS 276u
#define IOS6_PMGR_PARENT 0x0f000000u
#define IOS6_PMGR_CPU_TAG 0x63707549u

typedef struct {
    void *owner, *provider, *cpu_node;
    uint32_t phase, resources, functions, setups;
    uint32_t entries, exits, queries;
} Ios6PmgrState;

typedef struct {
    int (*prepare)(void *, void *);
    int (*install)(void *);
    int (*publish_function)(void *, void *);
    void (*remove_function)(void *);
    void (*restore_frontend)(void *);
    void (*publish_service)(void *);
} Ios6PmgrOps;

typedef struct {
    uintptr_t start, stop, free_owner, destruct, delete_owner;
    uintptr_t platform, setup, notify, query, unexpected;
} Ios6PmgrSlots;

int ios6_pmgr_prepare(Ios6PmgrState *, const Ios6PmgrOps *, void *, void *);
/* Registered or even externally allocated functions make unload unproven.
 * The caller must terminate explicitly if cleanup returns false. */
int ios6_pmgr_cleanup(Ios6PmgrState *, const Ios6PmgrOps *, void *);
int32_t ios6_pmgr_create(Ios6PmgrState *, void *, void *, void *, int,
                         uint32_t, uint32_t, void **, void *(*)(void));
int32_t ios6_pmgr_cpu_setup(Ios6PmgrState *, uint32_t, uint32_t *, uint32_t);
int32_t ios6_pmgr_interval(Ios6PmgrState *, uint32_t, uint32_t, uint64_t *);
void ios6_pmgr_fill_table(uintptr_t *, const uintptr_t *, const Ios6PmgrSlots *);
#endif
