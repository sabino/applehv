/* SPDX-License-Identifier: MIT */
#include "cow.h"

#define GUARD_WORDS 16u
#define GUARD_BYTES (GUARD_WORDS * 4u)
#define GUARD_VALUE 0xa64c0a5au
#define SECTOR_WORDS (AHV_STORAGE_SECTOR_BYTES / 4u)

int ahv_storage_cow_init(AhvStorageCow *cow, void *ram, size_t bytes,
                         uint32_t first_block, uint32_t blocks)
{
    if (!cow || !ram || ((uintptr_t)ram & 3u) || !blocks ||
        bytes > UINT32_MAX || bytes > UINTPTR_MAX - (uintptr_t)ram ||
        (uint64_t)first_block + blocks > (uint64_t)UINT32_MAX + 1u)
        return 0;
    uint64_t index_bytes = (uint64_t)blocks * 4u;
    uint64_t overhead = index_bytes + GUARD_BYTES * 2u;
    if (overhead + AHV_STORAGE_SECTOR_BYTES > bytes) return 0;
    uint32_t capacity = (uint32_t)((bytes - overhead) /
                                   AHV_STORAGE_SECTOR_BYTES);
    AhvStorageCow fresh = {
        .guard_first = ram,
        .index = (volatile uint32_t *)((uintptr_t)ram + GUARD_BYTES),
        .data = (volatile uint32_t *)((uintptr_t)ram + GUARD_BYTES +
                                      (size_t)index_bytes),
        .first_block = first_block, .blocks = blocks, .capacity = capacity
    };
    fresh.guard_last = fresh.data + (size_t)capacity * SECTOR_WORDS;
    for (uint32_t i = 0; i < GUARD_WORDS; i++) {
        fresh.guard_first[i] = GUARD_VALUE;
        fresh.guard_last[i] = GUARD_VALUE;
    }
    for (uint32_t i = 0; i < blocks; i++) fresh.index[i] = 0;
    *cow = fresh;
    return 1;
}

static int valid(const AhvStorageCow *cow)
{
    return cow && cow->index && cow->data && cow->blocks && cow->capacity &&
           cow->used <= cow->capacity;
}

int ahv_storage_cow_guards(const AhvStorageCow *cow)
{
    if (!valid(cow) || !cow->guard_first || !cow->guard_last) return 0;
    for (uint32_t i = 0; i < GUARD_WORDS; i++)
        if (cow->guard_first[i] != GUARD_VALUE ||
            cow->guard_last[i] != GUARD_VALUE) return 0;
    return 1;
}

AhvStorageCowResult ahv_storage_cow_read(const AhvStorageCow *cow, uint64_t block,
    uint8_t sector[AHV_STORAGE_SECTOR_BYTES])
{
    if (!valid(cow) || !sector) return AHV_STORAGE_COW_INVALID;
    if (block < cow->first_block || block - cow->first_block >= cow->blocks)
        return AHV_STORAGE_COW_MISS;
    uint32_t slot = cow->index[(uint32_t)(block - cow->first_block)];
    if (!slot) return AHV_STORAGE_COW_MISS;
    if (slot > cow->used) return AHV_STORAGE_COW_CORRUPT;
    const volatile uint32_t *data = cow->data + (size_t)(slot - 1u) * SECTOR_WORDS;
    for (uint32_t i = 0; i < SECTOR_WORDS; i++) {
        uint32_t word = data[i];
        for (uint32_t j = 0; j < 4; j++) sector[i * 4u + j] = word >> (j * 8u);
    }
    return AHV_STORAGE_COW_OK;
}

AhvStorageCowResult ahv_storage_cow_write(AhvStorageCow *cow, uint64_t block,
    const uint8_t sector[AHV_STORAGE_SECTOR_BYTES])
{
    if (!valid(cow) || !sector) return AHV_STORAGE_COW_INVALID;
    if (block < cow->first_block || block - cow->first_block >= cow->blocks)
        return AHV_STORAGE_COW_PROTECTED;
    uint32_t index = (uint32_t)(block - cow->first_block);
    uint32_t slot = cow->index[index];
    if (slot > cow->used) return AHV_STORAGE_COW_CORRUPT;
    if (!slot) {
        if (cow->used == cow->capacity) return AHV_STORAGE_COW_FULL;
        slot = cow->used + 1u;
    }
    volatile uint32_t *data = cow->data + (size_t)(slot - 1u) * SECTOR_WORDS;
    for (uint32_t i = 0; i < SECTOR_WORDS; i++) {
        uint32_t word = 0;
        for (uint32_t j = 0; j < 4; j++)
            word |= (uint32_t)sector[i * 4u + j] << (j * 8u);
        data[i] = word;
    }
    if (slot > cow->used) cow->used = slot;
    cow->index[index] = slot;
    return AHV_STORAGE_COW_OK;
}
