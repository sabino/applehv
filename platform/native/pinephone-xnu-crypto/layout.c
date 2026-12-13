/* SPDX-License-Identifier: MIT */
#include "layout.h"

static int extent(uint32_t value, uint32_t maximum)
{
    return value && !(value & 3u) && value <= maximum;
}
static int offsets(const uint32_t *values, unsigned count, uint32_t bytes)
{
    for (unsigned i = 0; i < count; ++i) {
        if ((values[i] & 3u) || values[i] >= bytes) return 0;
        for (unsigned j = 0; j < i; ++j)
            if (values[i] == values[j]) return 0;
    }
    return 1;
}
int ahv_aes_service_layout_valid(const AhvAesServiceLayout *layout)
{
    if (!layout || !extent(layout->object_bytes, 0x1000u) ||
        !extent(layout->object_table_bytes, AHV_AES_OBJECT_TABLE_BYTES) ||
        !extent(layout->meta_bytes, AHV_AES_META_BYTES) ||
        !extent(layout->meta_table_bytes, AHV_AES_META_TABLE_BYTES) ||
        !extent(layout->command_bytes, 0x100u)) return 0;
    uint32_t meta_fields[] = {layout->meta_parent_offset, layout->meta_count_offset};
    uint32_t object_fields[] = {layout->sync_limit_offset, layout->max_bytes_offset,
        layout->physical_alignment_offset};
    unsigned object_field_count = layout->physical_alignment_offset ? 3u : 2u;
    uint32_t inherited[] = {layout->progress_slot, layout->perform_slot};
    uint32_t descriptor[] = {layout->descriptor_read_slot,
        layout->descriptor_write_slot, layout->descriptor_release_slot};
    if (!meta_fields[0] || !meta_fields[1] || !object_fields[0] || !object_fields[1] ||
        !inherited[0] || !inherited[1] ||
        !descriptor[0] || !descriptor[1] || !descriptor[2] ||
        !offsets(meta_fields, 2, layout->meta_bytes) ||
        !offsets(object_fields, object_field_count, layout->object_bytes) ||
        !offsets(inherited, 2, layout->object_table_bytes) ||
        !offsets(descriptor, 3, 0x400u) ||
        !offsets(layout->object_slots, AHV_AES_SLOT_COUNT, layout->object_table_bytes) ||
        !offsets(layout->meta_slots, AHV_AES_META_SLOT_COUNT, layout->meta_table_bytes) ||
        !offsets(layout->command_fields, AHV_AES_COMMAND_COUNT, layout->command_bytes)) return 0;
    for (unsigned i = 0; i < AHV_AES_COMMAND_COUNT; ++i)
        if (!layout->command_fields[i]) return 0;
    for (unsigned i = 0; i < AHV_AES_SLOT_COUNT; ++i)
        if (layout->object_slots[i] == inherited[0] ||
            layout->object_slots[i] == inherited[1]) return 0;
    return 1;
}
int ahv_aes_service_prepare_tables(const AhvAesServiceLayout *layout,
    const uint32_t *object_source, const uint32_t *meta_source,
    uint32_t *object_destination, size_t object_destination_words,
    uint32_t *meta_destination, size_t meta_destination_words,
    const uint32_t object_methods[AHV_AES_SLOT_COUNT],
    const uint32_t meta_methods[AHV_AES_META_SLOT_COUNT])
{
    if (!ahv_aes_service_layout_valid(layout) || !object_source || !meta_source ||
        !object_destination || !meta_destination || !object_methods || !meta_methods ||
        object_destination_words < layout->object_table_bytes / 4u ||
        meta_destination_words < layout->meta_table_bytes / 4u) return 0;
    for (unsigned i = 0; i < AHV_AES_SLOT_COUNT; ++i)
        if (!(object_methods[i] & 1u)) return 0;
    for (unsigned i = 0; i < AHV_AES_META_SLOT_COUNT; ++i)
        if (!(meta_methods[i] & 1u)) return 0;
    for (unsigned i = 0; i < layout->object_table_bytes / 4u; ++i)
        object_destination[i] = object_source[i];
    for (unsigned i = 0; i < layout->meta_table_bytes / 4u; ++i)
        meta_destination[i] = meta_source[i];
    for (unsigned i = 0; i < AHV_AES_SLOT_COUNT; ++i)
        object_destination[layout->object_slots[i] / 4u] = object_methods[i];
    for (unsigned i = 0; i < AHV_AES_META_SLOT_COUNT; ++i)
        meta_destination[layout->meta_slots[i] / 4u] = meta_methods[i];
    return 1;
}
