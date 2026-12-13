/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_CONSOLE_JOURNAL_H
#define APPLEHV_PINEPHONE_XNU_CONSOLE_JOURNAL_H

#include <stdint.h>

#define AHV_JOURNAL_BYTES 4096u
#define AHV_JOURNAL_CAPACITY 508u
#define AHV_JOURNAL_STAGE 1u
#define AHV_JOURNAL_CONSOLE 2u
#define AHV_JOURNAL_STATUS 3u

typedef enum {
    AHV_JOURNAL_APPENDED = 0,
    AHV_JOURNAL_BAD_HEADER = 1,
    AHV_JOURNAL_FULL = 2,
    AHV_JOURNAL_BAD_EVENT = 3,
} AhvJournalResult;

/* The caller supplies an already mapped, writable 4 KiB AHV1 page.
 * Existing records are preserved. This producer freezes at 508 records.
 * Status payloads use signed 24-bit two's-complement representation.
 */
AhvJournalResult ahv_journal_append(volatile void *page,
                                    uint32_t kind, uint32_t payload);

#endif
