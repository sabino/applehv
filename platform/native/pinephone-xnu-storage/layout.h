/* SPDX-License-Identifier: MIT
 * Bounded class-table layout supplied by the exact kernel binding profile.
 */
#ifndef APPLEHV_MMC_NUB_LAYOUT_H
#define APPLEHV_MMC_NUB_LAYOUT_H
#include <stdint.h>
#include <stddef.h>

enum {
    AHV_MMC_OBJECT_TABLE_BYTES = 0x400,
    AHV_MMC_META_TABLE_BYTES = 0x50,
    AHV_MMC_META_BYTES = 0x18
};
typedef enum {
    AHV_MMC_SLOT_DESTRUCT, AHV_MMC_SLOT_DELETE, AHV_MMC_SLOT_GET_META,
    AHV_MMC_SLOT_READ32, AHV_MMC_SLOT_EJECT, AHV_MMC_SLOT_FORMAT,
    AHV_MMC_SLOT_CAPACITIES, AHV_MMC_SLOT_LOCK_MEDIA, AHV_MMC_SLOT_SYNC,
    AHV_MMC_SLOT_VENDOR, AHV_MMC_SLOT_PRODUCT, AHV_MMC_SLOT_REVISION,
    AHV_MMC_SLOT_INFO, AHV_MMC_SLOT_BLOCK_SIZE, AHV_MMC_SLOT_EJECTABLE,
    AHV_MMC_SLOT_LOCKABLE, AHV_MMC_SLOT_MAX_READ, AHV_MMC_SLOT_MAX_WRITE,
    AHV_MMC_SLOT_MAX_BLOCK, AHV_MMC_SLOT_MEDIA, AHV_MMC_SLOT_POLL,
    AHV_MMC_SLOT_REMOVABLE, AHV_MMC_SLOT_WRITE_PROTECTED,
    AHV_MMC_SLOT_COUNT
} AhvMmcObjectSlot;
typedef enum {
    AHV_MMC_META_DESTRUCT, AHV_MMC_META_DELETE, AHV_MMC_META_ALLOC,
    AHV_MMC_META_SLOT_COUNT
} AhvMmcMetaSlot;

typedef struct {
    uint32_t object_bytes, object_table_bytes, meta_bytes, meta_table_bytes;
    uint32_t meta_parent_offset, meta_count_offset;
    uint32_t object_slots[AHV_MMC_SLOT_COUNT];
    uint32_t meta_slots[AHV_MMC_META_SLOT_COUNT];
} AhvMmcNubLayout;

/* Generated from the central profile table by the public build tool. This
 * preserves the original bootstrap ABI for already-existing 4A102 callers.
 * New integrations select a profile by kernel hash and pass its layout.
 */
extern const AhvMmcNubLayout ahv_mmc_legacy_layout;

int ahv_mmc_nub_layout_valid(const AhvMmcNubLayout *layout);
/* Validate everything before writing destination tables. Inherited slots,
 * including new tail methods, are copied without changing their pointers.
 */
int ahv_mmc_nub_prepare_tables(const AhvMmcNubLayout *layout,
    const uint32_t *object_source, const uint32_t *meta_source,
    uint32_t *object_destination, size_t object_destination_words,
    uint32_t *meta_destination, size_t meta_destination_words,
    const uint32_t object_methods[AHV_MMC_SLOT_COUNT],
    const uint32_t meta_methods[AHV_MMC_META_SLOT_COUNT]);
#endif
