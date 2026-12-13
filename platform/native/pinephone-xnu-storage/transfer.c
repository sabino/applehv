/* SPDX-License-Identifier: MIT
 * Original bounded PIO-to-descriptor storage request adapter.
 * Transport, descriptor copying, and completion are injected by the caller.
 */
#include "transfer.h"

static void copy_request(AhvStorageRequest *destination,
                         const AhvStorageRequest *source)
{
    volatile unsigned char *to = (volatile unsigned char *)destination;
    const unsigned char *from = (const unsigned char *)source;
    for (unsigned i = 0; i < sizeof(*destination); ++i) to[i] = from[i];
}

int ahv_storage_queue_push(AhvStorageQueue *queue,
                           const AhvStorageRequest *request)
{
    if (!queue || !request || queue->count >= AHV_STORAGE_QUEUE_CAPACITY)
        return 0;
    uint32_t tail = (queue->head + queue->count) % AHV_STORAGE_QUEUE_CAPACITY;
    copy_request(&queue->entries[tail], request);
    ++queue->count;
    return 1;
}

int ahv_storage_queue_pop(AhvStorageQueue *queue, AhvStorageRequest *request)
{
    if (!queue || !request || !queue->count) return 0;
    copy_request(request, &queue->entries[queue->head]);
    queue->head = (queue->head + 1u) % AHV_STORAGE_QUEUE_CAPACITY;
    --queue->count;
    return 1;
}

AhvStorageTransferResult ahv_storage_transfer(
    const AhvStorageTransferOps *ops, const AhvStorageRequest *request)
{
    if (!request) {
        return AHV_STORAGE_TRANSFER_INVALID;
    }
    int writing = request->operation == AHV_STORAGE_OPERATION_WRITE;
    if ((request->operation != AHV_STORAGE_OPERATION_READ && !writing) ||
        request->direction != (writing ? AHV_STORAGE_DIRECTION_TO_DEVICE :
                               AHV_STORAGE_DIRECTION_FROM_DEVICE) ||
        !request->descriptor || !ops || !ops->complete ||
        (writing && (!ops->read_descriptor || !ops->write_sector)) ||
        (!writing && (!ops->read_sector || !ops->write_descriptor))) {
        return AHV_STORAGE_TRANSFER_INVALID;
    }
    if (!request->byte_count ||
        request->byte_offset % AHV_STORAGE_SECTOR_BYTES != 0 ||
        request->byte_count % AHV_STORAGE_SECTOR_BYTES != 0 ||
        request->descriptor_length < request->byte_count) {
        return AHV_STORAGE_TRANSFER_INVALID;
    }
    if (request->byte_offset > UINT64_MAX - request->byte_count) {
        return AHV_STORAGE_TRANSFER_BOUNDS;
    }
    if (request->byte_count > AHV_STORAGE_MAX_REQUEST_BYTES) {
        return AHV_STORAGE_TRANSFER_TOO_LARGE;
    }

    uint64_t first_lba = request->byte_offset / AHV_STORAGE_SECTOR_BYTES;
    uint64_t sectors = request->byte_count / AHV_STORAGE_SECTOR_BYTES;
    if (first_lba >= request->media_blocks ||
        sectors > request->media_blocks - first_lba) {
        return AHV_STORAGE_TRANSFER_BOUNDS;
    }
    if (writing) {
        if (!request->writable_block_count) {
            return AHV_STORAGE_TRANSFER_WRITE_PROTECTED;
        }
        if (request->writable_first_block >= request->media_blocks ||
            request->writable_block_count >
                request->media_blocks - request->writable_first_block) {
            return AHV_STORAGE_TRANSFER_BOUNDS;
        }
        if (first_lba < request->writable_first_block ||
            first_lba - request->writable_first_block >=
                request->writable_block_count ||
            sectors > request->writable_block_count -
                (first_lba - request->writable_first_block)) {
            return AHV_STORAGE_TRANSFER_WRITE_PROTECTED;
        }
    }

    _Alignas(uint32_t) uint8_t sector[AHV_STORAGE_SECTOR_BYTES];
    for (uint64_t index = 0; index < sectors; index++) {
        uint64_t descriptor_offset = index * AHV_STORAGE_SECTOR_BYTES;
        if (writing) {
            int64_t copied = ops->read_descriptor(
                ops->context, request->descriptor, descriptor_offset, sector,
                AHV_STORAGE_SECTOR_BYTES);
            if (copied != AHV_STORAGE_SECTOR_BYTES) {
                return AHV_STORAGE_TRANSFER_COPY_FAILED;
            }
            if (ops->write_sector(ops->context, first_lba + index, sector) != 0) {
                return AHV_STORAGE_TRANSFER_WRITE_FAILED;
            }
        } else {
            if (ops->read_sector(ops->context, first_lba + index, sector) != 0) {
                return AHV_STORAGE_TRANSFER_READ_FAILED;
            }
            int64_t copied = ops->write_descriptor(
                ops->context, request->descriptor, descriptor_offset, sector,
                AHV_STORAGE_SECTOR_BYTES);
            if (copied != AHV_STORAGE_SECTOR_BYTES) {
                return AHV_STORAGE_TRANSFER_COPY_FAILED;
            }
        }
    }

    ops->complete(ops->context, request->completion_target,
                  request->completion_action, request->completion_parameter,
                  0, (uint32_t)request->byte_count,
                  (uint32_t)(request->byte_count >> 32));
    return AHV_STORAGE_TRANSFER_OK;
}
