/* SPDX-License-Identifier: MIT */
#include "layout.h"

static int slots_valid(const uint32_t *slots, unsigned count, uint32_t bytes)
{
    for (unsigned i = 0; i < count; ++i) {
        if ((slots[i] & 3u) || slots[i] >= bytes) return 0;
        for (unsigned j = 0; j < i; ++j)
            if (slots[i] == slots[j]) return 0;
    }
    return 1;
}

int ahv_mmc_nub_layout_valid(const AhvMmcNubLayout *layout)
{
    if (!layout || !layout->object_bytes || (layout->object_bytes & 3u) ||
        layout->object_bytes > 0x1000u ||
        !layout->object_table_bytes || (layout->object_table_bytes & 3u) ||
        layout->object_table_bytes > AHV_MMC_OBJECT_TABLE_BYTES ||
        !layout->meta_table_bytes || (layout->meta_table_bytes & 3u) ||
        layout->meta_table_bytes > AHV_MMC_META_TABLE_BYTES ||
        !layout->meta_bytes || (layout->meta_bytes & 3u) ||
        layout->meta_bytes > AHV_MMC_META_BYTES ||
        !layout->meta_parent_offset || (layout->meta_parent_offset & 3u) ||
        layout->meta_parent_offset >= layout->meta_bytes ||
        !layout->meta_count_offset || (layout->meta_count_offset & 3u) ||
        layout->meta_count_offset >= layout->meta_bytes ||
        layout->meta_parent_offset == layout->meta_count_offset) return 0;
    return slots_valid(layout->object_slots, AHV_MMC_SLOT_COUNT,
                        layout->object_table_bytes) &&
           slots_valid(layout->meta_slots, AHV_MMC_META_SLOT_COUNT,
                        layout->meta_table_bytes);
}

int ahv_mmc_nub_prepare_tables(const AhvMmcNubLayout *layout,
    const uint32_t *object_source, const uint32_t *meta_source,
    uint32_t *object_destination, size_t object_destination_words,
    uint32_t *meta_destination, size_t meta_destination_words,
    const uint32_t object_methods[AHV_MMC_SLOT_COUNT],
    const uint32_t meta_methods[AHV_MMC_META_SLOT_COUNT])
{
    if (!ahv_mmc_nub_layout_valid(layout) || !object_source || !meta_source ||
        !object_destination || !meta_destination || !object_methods ||
        !meta_methods || object_destination_words < layout->object_table_bytes / 4u ||
        meta_destination_words < layout->meta_table_bytes / 4u) return 0;
    for (unsigned i = 0; i < AHV_MMC_SLOT_COUNT; ++i)
        if (!(object_methods[i] & 1u)) return 0;
    for (unsigned i = 0; i < AHV_MMC_META_SLOT_COUNT; ++i)
        if (!(meta_methods[i] & 1u)) return 0;
    for (unsigned i = 0; i < layout->object_table_bytes / 4u; ++i)
        object_destination[i] = object_source[i];
    for (unsigned i = 0; i < layout->meta_table_bytes / 4u; ++i)
        meta_destination[i] = meta_source[i];
    for (unsigned i = 0; i < AHV_MMC_SLOT_COUNT; ++i)
        object_destination[layout->object_slots[i] / 4u] = object_methods[i];
    for (unsigned i = 0; i < AHV_MMC_META_SLOT_COUNT; ++i)
        meta_destination[layout->meta_slots[i] / 4u] = meta_methods[i];
    return 1;
}
