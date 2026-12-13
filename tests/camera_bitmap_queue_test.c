/* SPDX-License-Identifier: MIT */
#include "camera_bitmap_queue.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    AhvCameraBitmapQueue pool;
    AhvCameraBitmapIO io;
    unsigned free_queue, acquire_fail, register_fail, insert_fail, bad_pixels;
    unsigned synchronous, collect_release, reenter, reenter_result;
    unsigned acquired, released, registered, deleted, recycled, inserted;
    unsigned held[32], live[32], next;
    AhvCameraBitmapRelease callback[32];
    void *cookie[32];
    uint8_t pixels[32][32];
} Fixture;
static void consume(Fixture *f, unsigned id)
{
    assert(f->live[id]);
    f->live[id] = 0;
    f->callback[id](0, id, 0, f->cookie[id]);
}
static unsigned collect(void *ctx, uintptr_t queue)
{
    Fixture *f = ctx;
    assert(queue == 11);
    if (f->collect_release) {
        f->collect_release = 0;
        for (unsigned i = 1; i <= f->next; ++i)
            if (f->live[i]) consume(f, i);
    }
    return f->free_queue;
}
static int acquire(void *ctx, uintptr_t surface, AhvCameraBitmapPixels *pixels)
{
    Fixture *f = ctx;
    assert(surface < 32 && !f->held[surface]);
    if (f->acquire_fail) return 1;
    f->held[surface] = 1;
    ++f->acquired;
    *pixels = (AhvCameraBitmapPixels){f->pixels[surface], 2, 2, 16, 32};
    if (f->bad_pixels == 1) pixels->stride = 7;
    if (f->bad_pixels == 2) pixels->bytes = 31;
    if (f->bad_pixels == 3) pixels->width = UINT32_MAX;
    if (f->bad_pixels == 4) pixels->base = NULL;
    if (f->bad_pixels == 5) pixels->height = 0;
    return 0;
}
static void release_pixels(void *ctx, uintptr_t surface)
{
    Fixture *f = ctx;
    assert(f->held[surface] == 1);
    f->held[surface] = 0;
    ++f->released;
}
static uint32_t register_buffer(void *ctx, uintptr_t queue,
                                const AhvCameraBitmapPixels *pixels)
{
    Fixture *f = ctx;
    assert(queue == 11 && pixels->stride == 16 && pixels->bytes == 32);
    if (f->register_fail) return 0;
    /* The binding sees the original bytes, including their stride. */
    const uint8_t *base = pixels->base;
    assert(base[0] == 0x38 && base[16] == 0xe7);
    ++f->registered;
    return ++f->next;
}
static void delete_buffer(void *ctx, uintptr_t queue, uint32_t id)
{
    Fixture *f = ctx;
    assert(queue == 11 && id > 0 && id <= f->next);
    ++f->deleted;
}
static int insert(void *ctx, uintptr_t queue, uint32_t id,
                   AhvCameraBitmapRelease callback, void *cookie)
{
    Fixture *f = ctx;
    assert(queue == 11);
    if (f->insert_fail) return 0;
    f->callback[id] = callback;
    f->cookie[id] = cookie;
    f->live[id] = 1;
    ++f->inserted;
    if (f->synchronous) consume(f, id);
    return 1;
}
static void recycle(void *ctx, uintptr_t device, uintptr_t surface)
{
    Fixture *f = ctx;
    assert(device == 22 && !f->held[surface]);
    ++f->recycled;
    if (f->reenter) {
        f->reenter = 0;
        assert(ahv_camera_bitmap_submit(&f->pool, &f->io, 11, 22, 17) ==
               (int)f->reenter_result);
    }
}
static void init(Fixture *f)
{
    memset(f, 0, sizeof(*f));
    f->free_queue = 2;
    f->io = (AhvCameraBitmapIO){f, collect, acquire, release_pixels,
                               register_buffer, delete_buffer, insert, recycle};
    for (unsigned i = 0; i < 32; ++i) {
        f->pixels[i][0] = 0x38;
        f->pixels[i][16] = 0xe7;
    }
}
static void drained(Fixture *f)
{
    for (unsigned i = 1; i <= f->next; ++i)
        if (f->live[i]) consume(f, i);
    assert(f->acquired == f->released);
    assert(f->registered == f->deleted);
    for (unsigned i = 0; i < AHV_CAMERA_BITMAP_SLOTS; ++i)
        assert(!f->pool.slots[i].state);
}
int main(void)
{
    Fixture f;
    init(&f);
    assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 1));
    assert(f.held[1] && !f.recycled && !f.deleted);
    f.callback[1](0, 99, 0, f.cookie[1]);
    assert(f.held[1]);
    consume(&f, 1);
    assert(f.recycled == 1);
    f.callback[1](0, 1, 0, f.cookie[1]);
    assert(f.recycled == 1);
    drained(&f);
    for (unsigned failure = 0; failure < 9; ++failure) {
        init(&f);
        if (failure == 0) f.free_queue = 0;
        else if (failure == 1) f.acquire_fail = 1;
        else if (failure == 2) f.register_fail = 1;
        else if (failure == 3) f.insert_fail = 1;
        else f.bad_pixels = failure - 3;
        assert(ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 1) == 1);
        assert(f.recycled == 1);
        drained(&f);
    }
    init(&f);
    for (unsigned i = 1; i <= AHV_CAMERA_BITMAP_SLOTS; ++i)
        assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, i));
    assert(ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 7) == 1);
    assert(f.recycled == 1 && f.acquired == AHV_CAMERA_BITMAP_SLOTS);
    f.collect_release = 1;
    assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 8));
    drained(&f);
    assert(f.recycled == 8);
    /* Six queued images retain their bytes independently. Out-of-order
     * completion can reuse slots without accepting an old release callback. */
    init(&f);
    f.free_queue = AHV_CAMERA_BITMAP_SLOTS;
    for (unsigned i = 1; i <= AHV_CAMERA_BITMAP_SLOTS; ++i)
        assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, i));
    consume(&f, 4);
    consume(&f, 2);
    consume(&f, 6);
    for (unsigned i = 7; i <= 9; ++i)
        assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, i));
    unsigned recycled = f.recycled;
    f.callback[4](0, 4, 0, f.cookie[4]);
    assert(f.recycled == recycled);
    for (unsigned i = 7; i <= 9; ++i)
        assert(f.held[i] && f.pixels[i][0] == 0x38 &&
               f.pixels[i][16] == 0xe7);
    drained(&f);
    assert(f.recycled == 9);
    /* Reserve one of six producer surfaces. At the ownership limit a new
     * frame recycles without locking pixels; completion makes room again. */
    init(&f);
    f.free_queue = AHV_CAMERA_BITMAP_SLOTS;
    f.pool.max_in_flight = AHV_CAMERA_BITMAP_SLOTS - 1;
    for (unsigned i = 1; i < AHV_CAMERA_BITMAP_SLOTS; ++i)
        assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, i));
    assert(ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 6) == 1);
    assert(f.pool.budget_drops == 1 && f.recycled == 1 &&
           f.acquired == 5 && !f.held[6]);
    consume(&f, 3);
    assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 6));
    assert(f.pool.budget_drops == 1 && f.held[6]);
    drained(&f);
    assert(f.recycled == 7);
    init(&f);
    f.pool.max_in_flight = AHV_CAMERA_BITMAP_SLOTS + 1;
    assert(ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 1) == -1);
    assert(!f.recycled && !f.acquired);
    /* A releasing slot stays reserved during reentrant recycling. With the
     * other five slots occupied, the nested submission must drop cleanly. */
    init(&f);
    f.free_queue = AHV_CAMERA_BITMAP_SLOTS;
    for (unsigned i = 1; i <= AHV_CAMERA_BITMAP_SLOTS; ++i)
        assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, i));
    f.reenter = f.reenter_result = 1;
    consume(&f, 3);
    assert(f.recycled == 2 && !f.held[17]);
    assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 17));
    drained(&f);
    assert(f.recycled == 8);
    init(&f);
    f.synchronous = 1;
    f.reenter = 1;
    assert(!ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 1));
    assert(f.recycled == 2 && f.inserted == 2);
    drained(&f);
    assert(ahv_camera_bitmap_submit(NULL, &f.io, 11, 22, 1) == -1);
    assert(ahv_camera_bitmap_submit(&f.pool, NULL, 11, 22, 1) == -1);
    f.io.insert = NULL;
    assert(ahv_camera_bitmap_submit(&f.pool, &f.io, 11, 22, 1) == -1);
    puts("camera bitmap queue ownership: PASS (synthetic)");
    return 0;
}
