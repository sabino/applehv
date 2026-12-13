/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_STORAGE_TRANSFER_H
#define APPLEHV_PINEPHONE_XNU_STORAGE_TRANSFER_H

#include <stdint.h>

#define AHV_STORAGE_SECTOR_BYTES 512u
#define AHV_STORAGE_MAX_REQUEST_SECTORS 128u
#define AHV_STORAGE_MAX_REQUEST_BYTES \
    (AHV_STORAGE_SECTOR_BYTES * AHV_STORAGE_MAX_REQUEST_SECTORS)

typedef enum {
    AHV_STORAGE_DIRECTION_FROM_DEVICE = 1,
    AHV_STORAGE_DIRECTION_TO_DEVICE = 2
} AhvStorageDirection;

typedef enum {
    AHV_STORAGE_OPERATION_READ = 0,
    AHV_STORAGE_OPERATION_WRITE = 1
} AhvStorageOperation;

typedef enum {
    AHV_STORAGE_TRANSFER_OK = 0,
    AHV_STORAGE_TRANSFER_INVALID = -1,
    AHV_STORAGE_TRANSFER_UNSUPPORTED = -2,
    AHV_STORAGE_TRANSFER_BOUNDS = -3,
    AHV_STORAGE_TRANSFER_TOO_LARGE = -4,
    AHV_STORAGE_TRANSFER_READ_FAILED = -5,
    AHV_STORAGE_TRANSFER_COPY_FAILED = -6,
    AHV_STORAGE_TRANSFER_WRITE_PROTECTED = -7,
    AHV_STORAGE_TRANSFER_WRITE_FAILED = -8
} AhvStorageTransferResult;

typedef int (*AhvStorageReadSector)(void *context, uint64_t lba,
                                    uint8_t sector[AHV_STORAGE_SECTOR_BYTES]);
typedef int (*AhvStorageWriteSector)(
    void *context, uint64_t lba,
    const uint8_t sector[AHV_STORAGE_SECTOR_BYTES]);
typedef int64_t (*AhvStorageReadDescriptor)(
    void *context, void *descriptor, uint64_t descriptor_offset,
    uint8_t sector[AHV_STORAGE_SECTOR_BYTES], uint32_t bytes);
typedef int64_t (*AhvStorageWriteDescriptor)(
    void *context, void *descriptor, uint64_t descriptor_offset,
    const uint8_t sector[AHV_STORAGE_SECTOR_BYTES], uint32_t bytes);
typedef void (*AhvStorageCompletion)(void *context, void *target,
                                     void *action, void *parameter,
                                     int32_t status, uint32_t actual_lo,
                                     uint32_t actual_hi);

typedef struct {
    void *context;
    AhvStorageReadSector read_sector;
    AhvStorageWriteSector write_sector;
    AhvStorageReadDescriptor read_descriptor;
    AhvStorageWriteDescriptor write_descriptor;
    AhvStorageCompletion complete;
} AhvStorageTransferOps;

typedef struct {
    AhvStorageOperation operation;
    AhvStorageDirection direction;
    void *descriptor;
    uint64_t media_blocks;
    uint64_t byte_offset;
    uint64_t byte_count;
    uint64_t descriptor_length;
    uint64_t writable_first_block;
    uint64_t writable_block_count;
    void *completion_target;
    void *completion_action;
    void *completion_parameter;
    uintptr_t submit_return_pc; /* Optional diagnostic; never dereferenced. */
} AhvStorageRequest;

/* Admission and removal are protected by the caller's sleepable mutex. */
#define AHV_STORAGE_QUEUE_CAPACITY 128u
typedef struct {
    AhvStorageRequest entries[AHV_STORAGE_QUEUE_CAPACITY];
    uint32_t head;
    uint32_t count;
} AhvStorageQueue;

int ahv_storage_queue_push(AhvStorageQueue *queue,
                           const AhvStorageRequest *request);
int ahv_storage_queue_pop(AhvStorageQueue *queue, AhvStorageRequest *request);

/*
 * Transfer a bounded 512-byte-aligned range. Writes require an explicit,
 * nonempty writable block interval fully within the medium. Only successful
 * transfers invoke `complete`, exactly once, with status zero and the full
 * byte count split into low/high words. Errors invoke no completion. Callers
 * may advertise up to 128 sectors per request. A later sector failure does
 * not roll back sectors already written by a multi-sector request; the caller
 * must report the failure and treat the filesystem state as untrusted.
 */
AhvStorageTransferResult ahv_storage_transfer(
    const AhvStorageTransferOps *ops, const AhvStorageRequest *request);

#endif
