/* SPDX-License-Identifier: MIT
 * Host component regression with original synthetic data and emitted layouts.
 * This does not execute the native nub's worker, mutex or overflow-list path.
 */
#include "layout.h"
#include "transfer.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern const AhvMmcNubLayout fixture_4a102, fixture_7e18;
enum { REQUESTS = AHV_STORAGE_QUEUE_CAPACITY + 1,
       DATA_FIRST = 256,
       OBJECT_WORDS = AHV_MMC_OBJECT_TABLE_BYTES / 4,
       META_WORDS = AHV_MMC_META_TABLE_BYTES / 4 };

typedef struct {
    unsigned id, sector_calls, descriptor_calls, completions;
} Cookie;

typedef struct {
    Cookie *active;
    unsigned next_completion;
    AhvStorageOperation operation;
} Io;

static char completion_action;

static uint64_t first_lba(const Cookie *cookie)
{
    return DATA_FIRST + (uint64_t)cookie->id * AHV_STORAGE_MAX_REQUEST_SECTORS;
}

static uint8_t pattern(uint64_t lba, unsigned byte)
{
    return (uint8_t)((lba * 17u) ^ (lba >> 8) ^ (byte * 7u + 3u));
}

static int read_sector(void *context, uint64_t lba, uint8_t sector[512])
{
    Io *io = context;
    Cookie *cookie = io->active;
    assert(io->operation == AHV_STORAGE_OPERATION_READ);
    assert(lba == first_lba(cookie) + cookie->sector_calls);
    ++cookie->sector_calls;
    for (unsigned i = 0; i < 512; ++i) sector[i] = pattern(lba, i);
    return 0;
}

static int64_t copy_to_descriptor(void *context, void *descriptor,
                                 uint64_t offset, const uint8_t sector[512],
                                 uint32_t bytes)
{
    Io *io = context;
    Cookie *cookie = descriptor;
    assert(io->operation == AHV_STORAGE_OPERATION_READ && cookie == io->active);
    assert(offset == (uint64_t)cookie->descriptor_calls * 512u);
    assert(bytes == 512 && offset + bytes <= 65536);
    uint64_t lba = first_lba(cookie) + offset / 512;
    for (unsigned i = 0; i < 512; ++i) assert(sector[i] == pattern(lba, i));
    ++cookie->descriptor_calls;
    return bytes;
}

static int64_t copy_from_descriptor(void *context, void *descriptor,
                                   uint64_t offset, uint8_t sector[512],
                                   uint32_t bytes)
{
    Io *io = context;
    Cookie *cookie = descriptor;
    assert(io->operation == AHV_STORAGE_OPERATION_WRITE && cookie == io->active);
    assert(offset == (uint64_t)cookie->descriptor_calls * 512u);
    assert(bytes == 512 && offset + bytes <= 65536);
    uint64_t lba = first_lba(cookie) + offset / 512;
    for (unsigned i = 0; i < 512; ++i) sector[i] = pattern(lba, i);
    ++cookie->descriptor_calls;
    return bytes;
}

static int write_sector(void *context, uint64_t lba, const uint8_t sector[512])
{
    Io *io = context;
    Cookie *cookie = io->active;
    assert(io->operation == AHV_STORAGE_OPERATION_WRITE);
    assert(lba == first_lba(cookie) + cookie->sector_calls);
    for (unsigned i = 0; i < 512; ++i) assert(sector[i] == pattern(lba, i));
    ++cookie->sector_calls;
    return 0;
}

static void complete(void *context, void *target, void *action, void *parameter,
                     int32_t status, uint32_t low, uint32_t high)
{
    Io *io = context;
    Cookie *cookie = io->active;
    assert(target == io && action == &completion_action && parameter == cookie);
    assert(status == 0 && low == 65536 && high == 0);
    assert(cookie->id == io->next_completion++);
    assert(cookie->completions++ == 0);
    assert(cookie->sector_calls == 128 && cookie->descriptor_calls == 128);
}

static AhvStorageRequest request_for(Io *io, Cookie *cookie)
{
    AhvStorageRequest request = {
        .operation = io->operation,
        .direction = io->operation == AHV_STORAGE_OPERATION_READ ?
                     AHV_STORAGE_DIRECTION_FROM_DEVICE : AHV_STORAGE_DIRECTION_TO_DEVICE,
        .descriptor = cookie,
        .media_blocks = DATA_FIRST + REQUESTS * AHV_STORAGE_MAX_REQUEST_SECTORS,
        .byte_offset = first_lba(cookie) * 512,
        .byte_count = 65536,
        .descriptor_length = 65536,
        .writable_first_block = DATA_FIRST,
        .writable_block_count = REQUESTS * AHV_STORAGE_MAX_REQUEST_SECTORS,
        .completion_target = io,
        .completion_action = &completion_action,
        .completion_parameter = cookie,
        .submit_return_pc = 0x1001u + cookie->id * 4u,
    };
    return request;
}

static void transfer(Io *io, AhvStorageRequest *request)
{
    io->active = request->descriptor;
    assert(request->submit_return_pc == 0x1001u + io->active->id * 4u);
    AhvStorageTransferOps ops = {
        .context = io, .read_sector = read_sector, .write_sector = write_sector,
        .read_descriptor = copy_from_descriptor,
        .write_descriptor = copy_to_descriptor, .complete = complete,
    };
    assert(ahv_storage_transfer(&ops, request) == AHV_STORAGE_TRANSFER_OK);
}

/* The same original transport has to remain reachable through each profile's
 * inherited table. Tokens stand for A32 Thumb entries, never host pointers. */
static void check_transport_slots(const AhvMmcNubLayout *layout)
{
    uint32_t source[OBJECT_WORDS], meta[META_WORDS];
    uint32_t object_table[OBJECT_WORDS], meta_table[META_WORDS];
    uint32_t methods[AHV_MMC_SLOT_COUNT], meta_methods[AHV_MMC_META_SLOT_COUNT];
    for (unsigned i = 0; i < OBJECT_WORDS; ++i) source[i] = 0x1001u + i * 4u;
    for (unsigned i = 0; i < META_WORDS; ++i) meta[i] = 0x2001u + i * 4u;
    for (unsigned i = 0; i < AHV_MMC_SLOT_COUNT; ++i) methods[i] = 0x3001u + i * 4u;
    for (unsigned i = 0; i < AHV_MMC_META_SLOT_COUNT; ++i) meta_methods[i] = 0x4001u + i * 4u;
    assert(ahv_mmc_nub_prepare_tables(layout, source, meta,
        object_table, OBJECT_WORDS, meta_table, META_WORDS, methods, meta_methods));
    assert(object_table[0x34c / 4] == methods[AHV_MMC_SLOT_READ32]);
    assert(object_table[0x384 / 4] == methods[AHV_MMC_SLOT_MAX_READ]);
    assert(object_table[0x388 / 4] == methods[AHV_MMC_SLOT_MAX_WRITE]);
}

static void full_queue_retry(AhvStorageOperation operation)
{
    AhvStorageQueue queue = {0}, before_rejection;
    Cookie cookies[REQUESTS] = {0};
    Io io = {.operation = operation};
    assert(AHV_STORAGE_MAX_REQUEST_BYTES == 65536);
    assert(AHV_STORAGE_MAX_REQUEST_SECTORS == 128);
    assert(AHV_STORAGE_QUEUE_CAPACITY == 128);
    for (unsigned i = 0; i < REQUESTS; ++i) cookies[i].id = i;
    for (unsigned i = 0; i < AHV_STORAGE_QUEUE_CAPACITY; ++i) {
        AhvStorageRequest request = request_for(&io, &cookies[i]);
        assert(ahv_storage_queue_push(&queue, &request));
    }
    AhvStorageRequest pending = request_for(&io, &cookies[REQUESTS - 1]);
    memcpy(&before_rejection, &queue, sizeof(queue));
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        assert(!ahv_storage_queue_push(&queue, &pending));
        assert(memcmp(&before_rejection, &queue, sizeof(queue)) == 0);
        assert(io.next_completion == 0);
    }

    AhvStorageRequest popped;
    assert(ahv_storage_queue_pop(&queue, &popped));
    assert(popped.descriptor == &cookies[0]);
    /* Retry exactly the rejected request after one slot becomes available. */
    assert(ahv_storage_queue_push(&queue, &pending));
    assert(queue.count == AHV_STORAGE_QUEUE_CAPACITY);
    assert(cookies[REQUESTS - 1].completions == 0);
    /* Admission owns a copy; changing the caller's request must not shorten it. */
    pending.byte_count = 512;
    pending.submit_return_pc = 0;
    transfer(&io, &popped);
    for (unsigned i = 1; i < REQUESTS; ++i) {
        assert(ahv_storage_queue_pop(&queue, &popped));
        assert(popped.descriptor == &cookies[i]);
        transfer(&io, &popped);
    }
    assert(!ahv_storage_queue_pop(&queue, &popped));
    assert(queue.count == 0 && queue.head == REQUESTS % AHV_STORAGE_QUEUE_CAPACITY);
    assert(io.next_completion == REQUESTS);
    for (unsigned i = 0; i < REQUESTS; ++i) {
        assert(cookies[i].completions == 1);
        assert(cookies[i].sector_calls == 128);
        assert(cookies[i].descriptor_calls == 128);
    }
}

static void exercise(const AhvMmcNubLayout *layout, const char *name)
{
    check_transport_slots(layout);
    full_queue_retry(AHV_STORAGE_OPERATION_READ);
    full_queue_retry(AHV_STORAGE_OPERATION_WRITE);
    printf("%s: 64 KiB reads/writes, full queue rejection/retry, FIFO, one completion: PASS\n", name);
}

int main(void)
{
    exercise(&fixture_4a102, "4A102");
    exercise(&fixture_7e18, "7E18");
    return 0;
}
