/* SPDX-License-Identifier: MIT
 * Synthetic inherited tables and commands; no kernel code or real keys.
 */
#include "layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern const AhvAesServiceLayout fixture_4a102, fixture_7e18;
enum { OBJECT_WORDS = AHV_AES_OBJECT_TABLE_BYTES / 4,
       META_WORDS = AHV_AES_META_TABLE_BYTES / 4 };
static uint32_t source[OBJECT_WORDS], meta[META_WORDS];
static uint32_t destination[OBJECT_WORDS], meta_destination[META_WORDS];
static uint32_t methods[AHV_AES_SLOT_COUNT], meta_methods[AHV_AES_META_SLOT_COUNT];
static void rejected(const AhvAesServiceLayout *layout)
{
    memset(destination, 0xa5, sizeof(destination));
    memset(meta_destination, 0xa5, sizeof(meta_destination));
    assert(!ahv_aes_service_prepare_tables(layout, source, meta, destination,
        OBJECT_WORDS, meta_destination, META_WORDS, methods, meta_methods));
    for (unsigned i = 0; i < OBJECT_WORDS; ++i) assert(destination[i] == 0xa5a5a5a5u);
    for (unsigned i = 0; i < META_WORDS; ++i) assert(meta_destination[i] == 0xa5a5a5a5u);
}
static void exercise(const AhvAesServiceLayout *layout)
{
    memset(destination, 0xa5, sizeof(destination));
    memset(meta_destination, 0xa5, sizeof(meta_destination));
    assert(ahv_aes_service_prepare_tables(layout, source, meta, destination,
        OBJECT_WORDS, meta_destination, META_WORDS, methods, meta_methods));
    for (unsigned i = 0; i < OBJECT_WORDS; ++i) {
        uint32_t expected = i < layout->object_table_bytes / 4 ? source[i] : 0xa5a5a5a5u;
        for (unsigned n = 0; n < AHV_AES_SLOT_COUNT; ++n)
            if (layout->object_slots[n] == i * 4) expected = methods[n];
        assert(destination[i] == expected);
    }
    for (unsigned i = 0; i < META_WORDS; ++i) {
        uint32_t expected = i < layout->meta_table_bytes / 4 ? meta[i] : 0xa5a5a5a5u;
        for (unsigned n = 0; n < AHV_AES_META_SLOT_COUNT; ++n)
            if (layout->meta_slots[n] == i * 4) expected = meta_methods[n];
        assert(meta_destination[i] == expected);
    }
    AhvAesServiceLayout bad = *layout;
    bad.command_fields[AHV_AES_COMMAND_STATUS] = bad.command_bytes;
    rejected(&bad);
    bad = *layout; bad.max_bytes_offset = bad.sync_limit_offset;
    rejected(&bad);
    bad = *layout; bad.physical_alignment_offset = bad.sync_limit_offset;
    rejected(&bad);
    bad = *layout; bad.physical_alignment_offset = bad.max_bytes_offset;
    rejected(&bad);
    bad = *layout; bad.physical_alignment_offset = bad.object_bytes;
    rejected(&bad);
    bad = *layout; bad.physical_alignment_offset = 3;
    rejected(&bad);
    bad = *layout; bad.descriptor_read_slot = 0;
    rejected(&bad);
    bad = *layout; bad.progress_slot = 0;
    rejected(&bad);
    bad = *layout; bad.perform_slot = 0;
    rejected(&bad);
    bad = *layout; bad.object_slots[AHV_AES_SLOT_SYNC] = bad.progress_slot;
    rejected(&bad);
    bad = *layout; bad.meta_slots[AHV_AES_META_ALLOC] = bad.meta_table_bytes;
    rejected(&bad);
    bad = *layout; bad.object_table_bytes = AHV_AES_OBJECT_TABLE_BYTES + 4;
    rejected(&bad);
    methods[AHV_AES_SLOT_SYNC] &= ~1u;
    rejected(layout);
    methods[AHV_AES_SLOT_SYNC] |= 1u;
    /* Swap two synthetic field locations to test access by profile offset. */
    AhvAesServiceLayout moved = *layout;
    moved.command_fields[AHV_AES_COMMAND_BYTES] = layout->command_fields[AHV_AES_COMMAND_STATUS];
    moved.command_fields[AHV_AES_COMMAND_STATUS] = layout->command_fields[AHV_AES_COMMAND_BYTES];
    assert(ahv_aes_service_layout_valid(&moved));
    uint32_t command[0x100 / 4];
    for (unsigned i = 0; i < sizeof(command) / sizeof(command[0]); ++i) command[i] = 0xdead0000u + i;
    unsigned index = moved.command_fields[AHV_AES_COMMAND_STATUS] / 4;
    *ahv_aes_command_field(&moved, command, AHV_AES_COMMAND_STATUS) = 0xe00002bcu;
    for (unsigned i = 0; i < sizeof(command) / sizeof(command[0]); ++i)
        assert(command[i] == (i == index ? 0xe00002bcu : 0xdead0000u + i));
}
int main(void)
{
    for (unsigned i = 0; i < OBJECT_WORDS; ++i) source[i] = 0x1001 + i * 4;
    for (unsigned i = 0; i < META_WORDS; ++i) meta[i] = 0x2001 + i * 4;
    for (unsigned i = 0; i < AHV_AES_SLOT_COUNT; ++i) methods[i] = 0x3001 + i * 4;
    for (unsigned i = 0; i < AHV_AES_META_SLOT_COUNT; ++i) meta_methods[i] = 0x4001 + i * 4;
    assert(fixture_4a102.physical_alignment_offset == 0);
    assert(fixture_7e18.physical_alignment_offset == 0x70);
    exercise(&fixture_4a102);
    exercise(&fixture_7e18);
    rejected(0);
    puts("AES layout bounds, inheritance and command fields: PASS");
    return 0;
}
