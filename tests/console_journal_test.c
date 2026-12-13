/* SPDX-License-Identifier: MIT */
#include "journal.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static uint32_t page[AHV_JOURNAL_BYTES / sizeof(uint32_t)];

static void seed(void)
{
    memset(page, 0, sizeof(page));
    page[0] = 0x31564841u;
    page[1] = 1u;
    page[2] = AHV_JOURNAL_CAPACITY;
    page[7] = 32u;
}

int main(void)
{
    seed();
    assert(ahv_journal_append(page, AHV_JOURNAL_STAGE, 101u) == AHV_JOURNAL_APPENDED);
    assert(page[3] == 1u && page[5] == 101u);
    assert(page[8] == 0x01000065u && page[9] == 1u);
    assert(ahv_journal_append(page, AHV_JOURNAL_CONSOLE, 'A') == AHV_JOURNAL_APPENDED);
    assert(page[10] == 0x02000041u && page[11] == 2u);
    assert(ahv_journal_append(page, AHV_JOURNAL_STATUS, 0xfffffeu) == AHV_JOURNAL_APPENDED);
    assert(page[12] == 0x03fffffeu && page[13] == 3u && page[5] == 101u);

    uint32_t saved[AHV_JOURNAL_BYTES / sizeof(uint32_t)];
    memcpy(saved, page, sizeof(page));
    assert(ahv_journal_append(page, AHV_JOURNAL_CONSOLE, 256u) == AHV_JOURNAL_BAD_EVENT);
    assert(ahv_journal_append(page, AHV_JOURNAL_STAGE, 0x1000000u) == AHV_JOURNAL_BAD_EVENT);
    assert(ahv_journal_append(0, AHV_JOURNAL_STAGE, 102u) == AHV_JOURNAL_BAD_EVENT);
    assert(ahv_journal_append((uint8_t *)page + 1u, AHV_JOURNAL_STAGE, 102u) == AHV_JOURNAL_BAD_EVENT);
    assert(memcmp(saved, page, sizeof(page)) == 0);

    page[0] = 0;
    assert(ahv_journal_append(page, AHV_JOURNAL_STAGE, 102u) == AHV_JOURNAL_BAD_HEADER);
    assert(memcmp(saved + 1, page + 1, sizeof(page) - 4u) == 0);
    seed();
    page[3] = AHV_JOURNAL_CAPACITY + 1u;
    assert(ahv_journal_append(page, AHV_JOURNAL_STAGE, 102u) == AHV_JOURNAL_BAD_HEADER);

    seed();
    page[3] = 25u;
    page[5] = 73u;
    page[8u + 24u * 2u] = 0x01000049u;
    page[8u + 24u * 2u + 1u] = 25u;
    assert(ahv_journal_append(page, AHV_JOURNAL_STAGE, 101u) == AHV_JOURNAL_APPENDED);
    assert(page[3] == 26u && page[5] == 101u);
    assert(page[8u + 24u * 2u] == 0x01000049u &&
           page[8u + 24u * 2u + 1u] == 25u);
    assert(page[8u + 25u * 2u] == 0x01000065u &&
           page[8u + 25u * 2u + 1u] == 26u);

    seed();
    for (uint32_t i = 0; i < AHV_JOURNAL_CAPACITY; ++i)
        assert(ahv_journal_append(page, AHV_JOURNAL_CONSOLE, i & 0xffu) == AHV_JOURNAL_APPENDED);
    assert(page[3] == AHV_JOURNAL_CAPACITY && page[4] == 1u);
    assert(page[8u + 507u * 2u + 1u] == 508u);
    memcpy(saved, page, sizeof(page));
    assert(ahv_journal_append(page, AHV_JOURNAL_STAGE, 102u) == AHV_JOURNAL_FULL);
    assert(memcmp(saved, page, sizeof(page)) == 0);
    return 0;
}
