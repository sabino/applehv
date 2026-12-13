#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "window.h"
#include "transfer.h"

static unsigned char disk[64][512], before[64][512], descriptor[2048];
static AhvStorageWindow window;
static unsigned writes, completed;
static int read_sector(void *ctx, uint64_t block, uint8_t *out)
{
    (void)ctx; uint32_t physical;
    if (!ahv_storage_window_translate(&window, block, &physical)) return -1;
    memcpy(out, disk[physical], 512); return 0;
}
static int write_sector(void *ctx, uint64_t block, const uint8_t *in)
{
    (void)ctx; uint32_t physical;
    if (!ahv_storage_window_translate(&window, block, &physical)) return -1;
    memcpy(disk[physical], in, 512); ++writes; return 0;
}
static int64_t from_descriptor(void *ctx, void *d, uint64_t offset,
                                uint8_t *out, uint32_t bytes)
{
    (void)ctx; assert(d == descriptor && offset + bytes <= sizeof(descriptor));
    memcpy(out, descriptor + offset, bytes); return bytes;
}
static int64_t to_descriptor(void *ctx, void *d, uint64_t offset,
                              const uint8_t *in, uint32_t bytes)
{
    (void)ctx; assert(d == descriptor && offset + bytes <= sizeof(descriptor));
    memcpy(descriptor + offset, in, bytes); return bytes;
}
static void complete(void *ctx, void *target, void *action, void *parameter,
                      int32_t status, uint32_t low, uint32_t high)
{
    (void)ctx; (void)target; (void)action; (void)parameter;
    assert(!status && low == 2048 && !high); ++completed;
}
int main(void)
{
    uint32_t physical = 123;
    assert(ahv_storage_window_init(&window, 64, 0, 0));
    assert(window.blocks == 64 && ahv_storage_window_translate(&window, 63, &physical));
    assert(physical == 63);
    assert(!ahv_storage_window_init(&window, 64, 1, 0));
    assert(window.blocks == 64);
    assert(!ahv_storage_window_init(&window, 64, 60, 5));
    assert(!ahv_storage_window_init(&window, 0, 0, 0));
    assert(ahv_storage_window_init(&window, UINT32_MAX, UINT32_MAX-1, 1));
    assert(ahv_storage_window_translate(&window, 0, &physical));
    assert(physical == UINT32_MAX-1);
    assert(!ahv_storage_window_translate(&window, UINT64_MAX, &physical));
    assert(physical == UINT32_MAX-1);
    assert(ahv_storage_window_init(&window, 64, 32, 16));
    for (unsigned i = 0; i < 64; ++i) memset(disk[i], i, 512);
    memcpy(before, disk, sizeof(disk)); memset(descriptor, 0xa5, sizeof(descriptor));
    AhvStorageTransferOps ops = {0, read_sector, write_sector,
                                  from_descriptor, to_descriptor, complete};
    AhvStorageRequest r = {0};
    r.operation = AHV_STORAGE_OPERATION_WRITE;
    r.direction = AHV_STORAGE_DIRECTION_TO_DEVICE; r.descriptor = descriptor;
    r.media_blocks = window.blocks; r.byte_offset = 8*512; r.byte_count = 2048;
    r.descriptor_length = 2048; r.writable_first_block = 8; r.writable_block_count = 4;
    assert(ahv_storage_transfer(&ops, &r) == AHV_STORAGE_TRANSFER_OK);
    assert(writes == 4 && completed == 1);
    for (unsigned i = 0; i < 64; ++i)
        if (i < 40 || i >= 44) assert(!memcmp(disk[i], before[i], 512));
    r.byte_offset = 7*512;
    assert(ahv_storage_transfer(&ops, &r) == AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
    r.byte_offset = 12*512;
    assert(ahv_storage_transfer(&ops, &r) == AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
    r.byte_offset = 16*512;
    assert(ahv_storage_transfer(&ops, &r) == AHV_STORAGE_TRANSFER_BOUNDS);
    assert(writes == 4 && completed == 1);
    r.operation = AHV_STORAGE_OPERATION_READ;
    r.direction = AHV_STORAGE_DIRECTION_FROM_DEVICE; r.byte_offset = 8*512;
    memset(descriptor, 0, sizeof(descriptor));
    assert(ahv_storage_transfer(&ops, &r) == AHV_STORAGE_TRANSFER_OK);
    assert(completed == 2 && writes == 4);
    for (unsigned i = 0; i < sizeof(descriptor); ++i) assert(descriptor[i] == 0xa5);
    puts("storage_window_test: PASS");
}
