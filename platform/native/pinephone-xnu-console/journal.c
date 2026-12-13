/* SPDX-License-Identifier: MIT */
#include "journal.h"
#include <stdint.h>

#define AHV_JOURNAL_MAGIC 0x31564841u /* AHV1 in little-endian memory */

static void journal_barrier(void)
{
#if defined(__arm__) || defined(__aarch64__)
    __asm__ volatile("dmb sy" ::: "memory");
#else
    __asm__ volatile("" ::: "memory");
#endif
}

AhvJournalResult ahv_journal_append(volatile void *page,
                                    uint32_t kind, uint32_t payload)
{
    if (!page || ((uintptr_t)page & 3u) ||
        kind < AHV_JOURNAL_STAGE || kind > AHV_JOURNAL_STATUS ||
        payload > 0xffffffu || (kind == AHV_JOURNAL_CONSOLE && payload > 0xffu))
        return AHV_JOURNAL_BAD_EVENT;

    volatile uint32_t *word = page;
    if (word[0] != AHV_JOURNAL_MAGIC || word[1] != 1u ||
        word[2] != AHV_JOURNAL_CAPACITY || word[6] != 0u || word[7] != 32u ||
        word[3] > AHV_JOURNAL_CAPACITY || word[4] > 1u)
        return AHV_JOURNAL_BAD_HEADER;

    uint32_t sequence = word[3];
    if (sequence == AHV_JOURNAL_CAPACITY)
        return AHV_JOURNAL_FULL;
    if (word[4] != 0u)
        return AHV_JOURNAL_BAD_HEADER;

    volatile uint32_t *record = &word[8u + sequence * 2u];
    record[1] = 0u;
    record[0] = (kind << 24) | payload;
    journal_barrier();
    record[1] = sequence + 1u;
    journal_barrier();
    if (kind == AHV_JOURNAL_STAGE)
        word[5] = payload;
    word[3] = sequence + 1u;
    if (sequence + 1u == AHV_JOURNAL_CAPACITY)
        word[4] = 1u;
    journal_barrier();
    return AHV_JOURNAL_APPENDED;
}
