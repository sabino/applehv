/* SPDX-License-Identifier: MIT
 * Original adapter declarations for reviewed 32-bit IOKit bindings.
 * Binding addresses and firmware-derived tables are supplied privately.
 */
#ifndef APPLEHV_MMC_NUB_H
#define APPLEHV_MMC_NUB_H
#include <stdint.h>
#include <stddef.h>
#include "layout.h"

typedef struct {
    const uintptr_t *object_vtable;
    const uintptr_t *meta_vtable;
    void *parent_meta;
    void *(*pre_load)(const char *name);
    int32_t (*post_load)(void *handle);
    void (*meta_construct)(void *self, const char *name, void *parent, uint32_t size);
    void *(*meta_lookup)(const char *name);
    void (*instance_constructed)(void *meta);
    void (*meta_destruct)(void *meta);
    void *(*object_alloc)(uint32_t size);
    void (*object_delete)(void *object, uint32_t size);
    void (*object_construct)(void *object, void *meta);
    void (*object_destruct)(void *object);
    int (*object_init)(void *object, void *dictionary);
    void (*object_release)(void *object);
    void *(*parent_service)(void);
    int (*attach)(void *object, void *parent);
    void (*register_service)(void *object, uint32_t options);
    /* Must return a Device/Strongly Ordered mapping on physical AArch32;
     * a cacheable mapping can hide MMC command completion from the CPU. */
    uintptr_t (*map_io)(uintptr_t address, uintptr_t size);
    int (*log)(const char *format, ...);
    void (*panic)(const char *format, ...);
    void *(*call_allocate)(void (*function)(void), void *context);
    int (*call_enter)(void *call);
    int (*call_free)(void *call);
    uint32_t fixture_blocks;
    uint32_t reads_enabled;
    uint32_t (*descriptor_length)(void *descriptor);
    uint32_t (*descriptor_direction)(void *descriptor);
    uint32_t (*descriptor_write)(void *descriptor, uint32_t offset,
                                 const void *data, uint32_t size);
    uint32_t writes_enabled;
    uint32_t writable_first_block;
    uint32_t writable_block_count;
    uint32_t (*descriptor_read)(void *descriptor, uint32_t offset,
                                void *data, uint32_t size);
    void *(*queue_lock_alloc)(void);
    void (*queue_lock_free)(void *lock);
    void (*queue_lock)(void *lock);
    void (*queue_unlock)(void *lock);
    /* Zero preserves the original MMC0/SD path. */
    uint32_t controller_profile;
    void (*delay_us)(uint32_t microseconds);
    int (*emmc_power_ready)(void);
    uint32_t emmc_exclusive_owner;
    /* Required for writable media: sync must yield and detect calls from its
     * own completion worker. Legacy read-only bindings may leave these zero. */
    void *(*current_thread)(void);
    void (*sleep_ms)(uint32_t milliseconds);
    /* Optional isolated logical disk within the physical user area. Physical
     * capacity still must equal fixture_blocks. Write bounds are logical.
     * Zero/zero preserves the whole-medium interface. Recompile bindings
     * with this header before linking a new nub. */
    uint32_t logical_first_block;
    uint32_t logical_block_count;
    /* Optional disposable RAM overlay for the entire writable interval.
     * Zero/zero preserves the existing storage policy. A nonzero pair requires
     * writes_enabled but NEVER arms or sends physical storage writes. map_io
     * must explicitly permit this exclusively reserved, page-aligned RAM.
     * All bindings must be recompiled after this structure changes. */
    uint32_t volatile_data_physical;
    uint32_t volatile_data_bytes;
} AhvMmcNubBindings;

enum { AHV_MMC_PROFILE_SD0 = 0, AHV_MMC_PROFILE_EMMC2 = 1 };

/* One pinned synthetic card; writes require an explicit bounded opt-in. */
int ahv_mmc_nub_bootstrap(const AhvMmcNubBindings *bindings);
/* The integration selects this layout and all function/table bindings by the
 * kernel content hash. The original entry point retains its 4A102 ABI.
 */
int ahv_mmc_nub_bootstrap_with_layout(const AhvMmcNubBindings *bindings,
                                     const AhvMmcNubLayout *layout);
#endif
