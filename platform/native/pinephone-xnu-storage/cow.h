/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_STORAGE_COW_H
#define APPLEHV_STORAGE_COW_H
#include <stddef.h>
#include <stdint.h>
#include "transfer.h"

/* Volatile, sector-granular writes into caller-owned reserved RAM. There is
 * deliberately no backing-device write callback. The caller serializes all
 * access and supplies physical reads only when read returns MISS. Reinitializing
 * discards all writes. Success means visible for this boot, never durable. */
typedef struct {
    volatile uint32_t *index;
    volatile uint32_t *data;
    volatile uint32_t *guard_first;
    volatile uint32_t *guard_last;
    uint32_t first_block, blocks, capacity, used;
} AhvStorageCow;

typedef enum {
    AHV_STORAGE_COW_OK = 0,
    AHV_STORAGE_COW_MISS = 1,
    AHV_STORAGE_COW_INVALID = -1,
    AHV_STORAGE_COW_PROTECTED = -2,
    AHV_STORAGE_COW_FULL = -3,
    AHV_STORAGE_COW_CORRUPT = -4
} AhvStorageCowResult;

/* RAM must be 4-byte aligned, exclusively owned and consistently mapped.
 * Space holds two 64-byte guards, a four-byte index per logical sector and
 * as many complete data sectors as fit. Invalid initialization changes nothing. */
int ahv_storage_cow_init(AhvStorageCow *cow, void *ram, size_t bytes,
                         uint32_t first_block, uint32_t blocks);
int ahv_storage_cow_guards(const AhvStorageCow *cow);
AhvStorageCowResult ahv_storage_cow_read(const AhvStorageCow *cow, uint64_t block,
    uint8_t sector[AHV_STORAGE_SECTOR_BYTES]);
AhvStorageCowResult ahv_storage_cow_write(AhvStorageCow *cow, uint64_t block,
    const uint8_t sector[AHV_STORAGE_SECTOR_BYTES]);
#endif
