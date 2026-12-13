/* SPDX-License-Identifier: MIT
 * Synthetic pointers only; both layouts are emitted from the reviewed table.
 */
#include "layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

extern const AhvMmcNubLayout fixture_4a102, fixture_7e18;
enum { OBJECT_WORDS = AHV_MMC_OBJECT_TABLE_BYTES / 4,
       META_WORDS = AHV_MMC_META_TABLE_BYTES / 4 };
static uint32_t object_source[OBJECT_WORDS], meta_source[META_WORDS];
static uint32_t object_destination[OBJECT_WORDS], meta_destination[META_WORDS];
static uint32_t methods[AHV_MMC_SLOT_COUNT], meta_methods[AHV_MMC_META_SLOT_COUNT];

static void reset_destinations(void)
{
    memset(object_destination, 0xa5, sizeof(object_destination));
    memset(meta_destination, 0xa5, sizeof(meta_destination));
}

static void rejected(const AhvMmcNubLayout *layout, size_t object_words,
                     size_t meta_words)
{
    reset_destinations();
    assert(!ahv_mmc_nub_prepare_tables(layout, object_source, meta_source,
        object_destination, object_words, meta_destination, meta_words,
        methods, meta_methods));
    for (unsigned i = 0; i < OBJECT_WORDS; ++i)
        assert(object_destination[i] == 0xa5a5a5a5u);
    for (unsigned i = 0; i < META_WORDS; ++i)
        assert(meta_destination[i] == 0xa5a5a5a5u);
}

static void exercise(const AhvMmcNubLayout *layout)
{
    reset_destinations();
    assert(ahv_mmc_nub_prepare_tables(layout, object_source, meta_source,
        object_destination, OBJECT_WORDS, meta_destination, META_WORDS,
        methods, meta_methods));
    for (unsigned i = 0; i < OBJECT_WORDS; ++i) {
        uint32_t expected = i < layout->object_table_bytes / 4 ?
                            object_source[i] : 0xa5a5a5a5u;
        for (unsigned slot = 0; slot < AHV_MMC_SLOT_COUNT; ++slot)
            if (layout->object_slots[slot] == i * 4) expected = methods[slot];
        assert(object_destination[i] == expected);
    }
    for (unsigned i = 0; i < META_WORDS; ++i) {
        uint32_t expected = i < layout->meta_table_bytes / 4 ?
                            meta_source[i] : 0xa5a5a5a5u;
        for (unsigned slot = 0; slot < AHV_MMC_META_SLOT_COUNT; ++slot)
            if (layout->meta_slots[slot] == i * 4) expected = meta_methods[slot];
        assert(meta_destination[i] == expected);
    }
    rejected(layout, layout->object_table_bytes / 4 - 1, META_WORDS);
    rejected(layout, OBJECT_WORDS, layout->meta_table_bytes / 4 - 1);
    AhvMmcNubLayout bad = *layout;
    bad.object_slots[1] = bad.object_slots[0];
    rejected(&bad, OBJECT_WORDS, META_WORDS);
    bad = *layout; bad.object_slots[1] = layout->object_table_bytes;
    rejected(&bad, OBJECT_WORDS, META_WORDS);
    bad = *layout; ++bad.meta_slots[0];
    rejected(&bad, OBJECT_WORDS, META_WORDS);
    bad = *layout; bad.meta_parent_offset = bad.meta_count_offset;
    rejected(&bad, OBJECT_WORDS, META_WORDS);
    bad = *layout; bad.object_table_bytes = AHV_MMC_OBJECT_TABLE_BYTES + 4;
    rejected(&bad, OBJECT_WORDS, META_WORDS);
    methods[AHV_MMC_SLOT_COUNT - 1] &= ~1u;
    rejected(layout, OBJECT_WORDS, META_WORDS);
    methods[AHV_MMC_SLOT_COUNT - 1] |= 1u;
    meta_methods[AHV_MMC_META_SLOT_COUNT - 1] &= ~1u;
    rejected(layout, OBJECT_WORDS, META_WORDS);
    meta_methods[AHV_MMC_META_SLOT_COUNT - 1] |= 1u;
}

int main(void)
{
    for (unsigned i = 0; i < OBJECT_WORDS; ++i) object_source[i] = 0x1001 + i * 4;
    for (unsigned i = 0; i < META_WORDS; ++i) meta_source[i] = 0x2001 + i * 4;
    for (unsigned i = 0; i < AHV_MMC_SLOT_COUNT; ++i) methods[i] = 0x3001 + i * 4;
    for (unsigned i = 0; i < AHV_MMC_META_SLOT_COUNT; ++i) meta_methods[i] = 0x4001 + i * 4;
    exercise(&fixture_4a102);
    exercise(&fixture_7e18);
    /* New attributes, idle and discard methods retain the base pointers. */
    for (unsigned offset = 0x3ac; offset < 0x3b8; offset += 4)
        assert(object_destination[offset / 4] == 0xa5a5a5a5u);
    assert(ahv_mmc_nub_prepare_tables(&fixture_7e18, object_source, meta_source,
        object_destination, OBJECT_WORDS, meta_destination, META_WORDS,
        methods, meta_methods));
    for (unsigned offset = 0x3ac; offset < 0x3b8; offset += 4)
        assert(object_destination[offset / 4] == object_source[offset / 4]);
    rejected(0, OBJECT_WORDS, META_WORDS);
    puts("storage layout bounds and inheritance: PASS");
    return 0;
}
