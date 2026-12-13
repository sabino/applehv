/* SPDX-License-Identifier: MIT */
#include "cow.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { BLOCKS = 16, FIRST = 4, WRITABLE = 8,
       RAM_BYTES = 128 + WRITABLE * 4 + 3 * 512 };
typedef struct {
    AhvStorageCow cow;
    uint32_t ram[RAM_BYTES / 4 + 2];
    uint8_t backing[BLOCKS][512];
    unsigned physical_reads, completions;
} Fixture;

static int read_sector(void *context, uint64_t block, uint8_t *sector)
{
    Fixture *f = context;
    AhvStorageCowResult r = ahv_storage_cow_read(&f->cow, block, sector);
    if (r == AHV_STORAGE_COW_OK) return 0;
    if (r != AHV_STORAGE_COW_MISS || block >= BLOCKS) return -1;
    f->physical_reads++;
    memcpy(sector, f->backing[block], 512);
    return 0;
}

static int write_sector(void *context, uint64_t block, const uint8_t *sector)
{
    return ahv_storage_cow_write(&((Fixture *)context)->cow, block, sector) ==
           AHV_STORAGE_COW_OK ? 0 : -1;
}

static int64_t descriptor_read(void *context, void *descriptor, uint64_t offset,
                                uint8_t *sector, uint32_t bytes)
{
    (void)context;
    memcpy(sector, (uint8_t *)descriptor + offset, bytes);
    return bytes;
}

static int64_t descriptor_write(void *context, void *descriptor, uint64_t offset,
                                 const uint8_t *sector, uint32_t bytes)
{
    (void)context;
    memcpy((uint8_t *)descriptor + offset, sector, bytes);
    return bytes;
}

static void complete(void *context, void *target, void *action, void *parameter,
                      int32_t status, uint32_t low, uint32_t high)
{
    (void)target; (void)action; (void)parameter;
    assert(status == 0 && low > 0 && high == 0);
    ((Fixture *)context)->completions++;
}

static AhvStorageTransferResult transfer(Fixture *f, unsigned writing,
                                          unsigned block, unsigned count,
                                          uint8_t *buffer)
{
    AhvStorageTransferOps ops = {f, read_sector, write_sector, descriptor_read,
                                  descriptor_write, complete};
    AhvStorageRequest request = {
        .operation = writing ? AHV_STORAGE_OPERATION_WRITE : AHV_STORAGE_OPERATION_READ,
        .direction = writing ? AHV_STORAGE_DIRECTION_TO_DEVICE : AHV_STORAGE_DIRECTION_FROM_DEVICE,
        .descriptor = buffer, .media_blocks = BLOCKS,
        .byte_offset = block * 512u, .byte_count = count * 512u,
        .descriptor_length = count * 512u, .writable_first_block = FIRST,
        .writable_block_count = WRITABLE
    };
    return ahv_storage_transfer(&ops, &request);
}

int main(void)
{
    Fixture f = {0};
    memset(f.ram, 0xb7, sizeof(f.ram));
    for (unsigned b = 0; b < BLOCKS; b++)
        memset(f.backing[b], b, sizeof(f.backing[b]));
    uint8_t backing_before[sizeof(f.backing)];
    memcpy(backing_before, f.backing, sizeof(backing_before));
    assert(ahv_storage_cow_init(&f.cow, f.ram + 1, RAM_BYTES, FIRST, WRITABLE));
    assert(f.cow.capacity == 3 && f.cow.used == 0);
    assert(ahv_storage_cow_guards(&f.cow));
    uint8_t input[1537], output[1537]; /* Deliberately unaligned descriptors. */
    for (unsigned i = 0; i < sizeof(input); i++) input[i] = i * 13u + i / 512u;
    assert(transfer(&f, 0, 0, 1, output + 1) == AHV_STORAGE_TRANSFER_OK);
    assert(f.physical_reads == 1 && output[1] == 0);
    assert(transfer(&f, 1, 4, 2, input + 1) == AHV_STORAGE_TRANSFER_OK);
    assert(f.cow.used == 2);
    assert(transfer(&f, 0, 4, 3, output + 1) == AHV_STORAGE_TRANSFER_OK);
    assert(memcmp(input + 1, output + 1, 1024) == 0);
    for (unsigned i = 1025; i < 1537; i++) assert(output[i] == 6);
    assert(f.physical_reads == 2);
    /* Updating a dirty sector consumes no new slot. */
    memset(input + 1, 0x95, 512);
    assert(transfer(&f, 1, 4, 1, input + 1) == AHV_STORAGE_TRANSFER_OK);
    assert(f.cow.used == 2);
    assert(transfer(&f, 0, 4, 1, output + 1) == AHV_STORAGE_TRANSFER_OK);
    assert(memcmp(input + 1, output + 1, 512) == 0);
    /* Both policy layers reject root/GPT/out-of-volume writes. */
    unsigned completions = f.completions;
    for (unsigned b = 0; b < BLOCKS; b++) {
        if (b >= FIRST && b < FIRST + WRITABLE) continue;
        assert(transfer(&f, 1, b, 1, input + 1) == AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
        assert(ahv_storage_cow_write(&f.cow, b, input + 1) == AHV_STORAGE_COW_PROTECTED);
    }
    assert(ahv_storage_cow_write(&f.cow, UINT64_MAX, input + 1) == AHV_STORAGE_COW_PROTECTED);
    assert(transfer(&f, 1, 3, 2, input + 1) == AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
    assert(f.completions == completions && f.cow.used == 2);
    /* A multi-sector request can fail after its first sector: no success
     * completion, and no physical fallback even when RAM is full. */
    assert(transfer(&f, 1, 6, 2, input + 1) == AHV_STORAGE_TRANSFER_WRITE_FAILED);
    assert(f.completions == completions && f.cow.used == 3);
    assert(ahv_storage_cow_read(&f.cow, 6, output + 1) == AHV_STORAGE_COW_OK);
    assert(ahv_storage_cow_read(&f.cow, 7, output + 1) == AHV_STORAGE_COW_MISS);
    assert(ahv_storage_cow_write(&f.cow, 11, input + 1) == AHV_STORAGE_COW_FULL);
    assert(ahv_storage_cow_write(&f.cow, 4, input + 1) == AHV_STORAGE_COW_OK);
    assert(memcmp(f.backing, backing_before, sizeof(backing_before)) == 0);
    /* Corrupt slot metadata cannot turn into an out-of-range RAM access. */
    f.cow.index[0] = UINT32_MAX;
    memset(output, 0x36, sizeof(output));
    assert(ahv_storage_cow_read(&f.cow, FIRST, output + 1) == AHV_STORAGE_COW_CORRUPT);
    assert(ahv_storage_cow_write(&f.cow, FIRST, input + 1) == AHV_STORAGE_COW_CORRUPT);
    for (unsigned i = 0; i < sizeof(output); i++) assert(output[i] == 0x36);
    assert(f.ram[0] == 0xb7b7b7b7u && f.ram[RAM_BYTES / 4 + 1] == 0xb7b7b7b7u);
    f.cow.guard_last[15] ^= 1;
    assert(!ahv_storage_cow_guards(&f.cow));
    /* Fresh boot discards all previous writes without clearing the backing. */
    assert(ahv_storage_cow_init(&f.cow, f.ram + 1, RAM_BYTES, FIRST, WRITABLE));
    assert(f.cow.used == 0 && ahv_storage_cow_guards(&f.cow));
    assert(transfer(&f, 0, FIRST, 1, output + 1) == AHV_STORAGE_TRANSFER_OK);
    for (unsigned i = 1; i <= 512; i++) assert(output[i] == FIRST);
    AhvStorageCow saved = f.cow;
    assert(!ahv_storage_cow_init(&f.cow, (uint8_t *)f.ram + 1, RAM_BYTES, FIRST, WRITABLE));
    assert(!ahv_storage_cow_init(&f.cow, f.ram, 511, FIRST, WRITABLE));
    assert(!ahv_storage_cow_init(&f.cow, f.ram, RAM_BYTES, FIRST, 0));
    assert(!ahv_storage_cow_init(&f.cow, f.ram, RAM_BYTES, UINT32_MAX, 2));
    assert(!ahv_storage_cow_init(&f.cow, f.ram, RAM_BYTES, 0, UINT32_MAX));
    assert(!ahv_storage_cow_init(&f.cow, (void *)(UINTPTR_MAX - 3u), 1024, 0, 1));
    assert(memcmp(&saved, &f.cow, sizeof(saved)) == 0);
    assert(memcmp(f.backing, backing_before, sizeof(backing_before)) == 0);
    puts("STORAGE_VOLATILE_OVERLAY_PASS");
    return 0;
}
