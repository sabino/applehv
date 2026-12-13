/* SPDX-License-Identifier: MIT */
#include "camera_native_jpeg.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t data[8];
    unsigned encoded, locked, unlocked, released;
    uint32_t capacity, format, length;
    int32_t encode_error, lock_error, unlock_error;
    unsigned omit_surface, omit_address;
} Fixture;
static Fixture f;
static int32_t encode(void *sample, void **surface, uint32_t *length)
{
    assert(sample == (void *)123);
    ++f.encoded; *surface = f.omit_surface ? 0 : &f; *length = f.length;
    return f.encode_error;
}
static int32_t lock(void *surface, uint32_t flags, void *seed)
{ assert(surface == &f && flags == 1 && !seed); ++f.locked; return f.lock_error; }
static int32_t unlock(void *surface, uint32_t flags, void *seed)
{ assert(surface == &f && flags == 1 && !seed); ++f.unlocked; return f.unlock_error; }
static uint32_t bytes(void *surface) { assert(surface == &f); return f.capacity; }
static uint32_t format(void *surface) { assert(surface == &f); return f.format; }
static const uint8_t *address(void *surface)
{ assert(surface == &f); return f.omit_address ? 0 : f.data; }
static void release(void *surface) { assert(surface == &f); ++f.released; }
static void init(AhvCameraNativeJPEGAPI *api)
{
    f = (Fixture){.data = {0xff,0xd8,0x01,0x02,0xff,0xd9,0xa5,0xa5},
                  .capacity = 8, .format = 0x4a504547, .length = 6};
    *api = (AhvCameraNativeJPEGAPI){encode, lock, unlock, bytes, format, address, release};
}
static int32_t run(const AhvCameraNativeJPEGAPI *api, void **surface, uint32_t *length)
{
    /* The optional scratch parameter must not be dereferenced or passed as
     * an extra argument to the stock three-argument software encoder. */
    return ahv_camera_native_jpeg(api, (void *)123, (void *)1, surface, length);
}
int main(void)
{
    AhvCameraNativeJPEGAPI api; init(&api);
    void *surface = (void *)99; uint32_t length = 99;
    assert(!run(&api, &surface, &length) && surface == &f && length == 6);
    assert(f.encoded == 1 && f.locked == 1 && f.unlocked == 1 && !f.released);
    init(&api); f.encode_error = -5;
    assert(run(&api, &surface, &length) == -5 && !surface && !length);
    assert(f.released == 1 && !f.locked);
    init(&api); f.omit_surface = 1;
    assert(run(&api, &surface, &length) && !surface && !length && !f.released);
    init(&api); f.length = 0;
    assert(run(&api, &surface, &length) && f.released == 1 && !f.locked);
    init(&api); f.lock_error = -6;
    assert(run(&api, &surface, &length) == -6 && f.released == 1 && !f.unlocked);
    init(&api); f.unlock_error = -7;
    assert(run(&api, &surface, &length) == -7 && !surface && !length && f.released == 1);
    for (unsigned fail = 0; fail < 5; ++fail) {
        init(&api);
        if (fail == 0) f.length = 0xffffffff;
        if (fail == 1) f.capacity = 0x400001;
        if (fail == 2) f.format = 0x42475241;
        if (fail == 3) f.data[5] = 0;
        if (fail == 4) f.omit_address = 1;
        assert(run(&api, &surface, &length) && !surface && !length);
        assert(f.released == 1 && f.locked == 1 && f.unlocked == 1);
    }
    init(&api); api.release = 0;
    assert(run(&api, &surface, &length) && !surface && !length && !f.encoded);
    init(&api);
    assert(run(&api, 0, &length) && !f.encoded);
    assert(run(&api, &surface, 0) && !f.encoded);
    assert(ahv_camera_native_jpeg(&api, 0, 0, &surface, &length) && !surface && !length && !f.encoded);
    puts("native JPEG ABI, compressed IOSurface ownership, markers and failed-output cleanup passed");
    return 0;
}
