/* SPDX-License-Identifier: MIT */
#include "camera_bitmap_queue.h"

enum { SLOT_FREE, SLOT_PREPARING, SLOT_QUEUED, SLOT_RELEASING };

static void release_frame(uint32_t unused, uint32_t buffer, uint32_t token,
                          void *cookie)
{
    AhvCameraBitmapSlot *slot = cookie;
    const AhvCameraBitmapIO *io = slot->io;
    (void)unused;
    (void)token;
    if (slot->state != SLOT_QUEUED || slot->buffer != buffer) return;
    slot->state = SLOT_RELEASING;
    io->delete_buffer(io->context, slot->queue, buffer);
    io->release_pixels(io->context, slot->surface);
    /* Keep the slot reserved while recycling: that call may submit again. */
    io->recycle(io->context, slot->device, slot->surface);
    slot->state = SLOT_FREE;
}

int ahv_camera_bitmap_submit(AhvCameraBitmapQueue *pool,
                             const AhvCameraBitmapIO *io, uintptr_t queue,
                             uintptr_t device, uintptr_t surface)
{
    AhvCameraBitmapSlot *slot = NULL;
    AhvCameraBitmapPixels pixels = {0};
    unsigned active = 0, limit;
    if (!pool || !io || !io->collect || !io->acquire ||
        !io->release_pixels || !io->register_buffer || !io->delete_buffer ||
        !io->insert || !io->recycle || !queue || !device || !surface)
        return -1;
    limit = pool->max_in_flight;
    if (limit > AHV_CAMERA_BITMAP_SLOTS) return -1;
    if (!limit) limit = AHV_CAMERA_BITMAP_SLOTS;
    if (!io->collect(io->context, queue)) goto drop;
    for (unsigned i = 0; i < AHV_CAMERA_BITMAP_SLOTS; ++i) {
        if (pool->slots[i].state != SLOT_FREE) ++active;
        else if (!slot) slot = &pool->slots[i];
    }
    if (!slot || active >= limit) {
        ++pool->budget_drops;
        goto drop;
    }
    slot->state = SLOT_PREPARING;
    slot->io = io;
    slot->queue = queue;
    slot->device = device;
    slot->surface = surface;
    if (io->acquire(io->context, surface, &pixels)) goto free_slot;
    if (!pixels.base || !pixels.width || !pixels.height ||
        pixels.width > UINT32_MAX / 4u ||
        pixels.stride < pixels.width * 4u ||
        pixels.height > SIZE_MAX / pixels.stride ||
        pixels.bytes < (size_t)pixels.stride * pixels.height)
        goto release_pixels;
    slot->buffer = io->register_buffer(io->context, queue, &pixels);
    if (!slot->buffer) goto release_pixels;
    slot->state = SLOT_QUEUED;
    if (io->insert(io->context, queue, slot->buffer, release_frame, slot))
        return 0;
    release_frame(0, slot->buffer, 0, slot);
    return 1;

release_pixels:
    io->release_pixels(io->context, surface);
free_slot:
    io->recycle(io->context, device, surface);
    slot->state = SLOT_FREE;
    return 1;
drop:
    io->recycle(io->context, device, surface);
    return 1;
}
