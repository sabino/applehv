/* SPDX-License-Identifier: MIT */
#include "camera_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { PHOTO_BYTES = 640 * 480 * 2, THUMB_BYTES = 400 * 300 * 4 };
static uint8_t capture[PHOTO_BYTES], photo[PHOTO_BYTES + 32], thumbnail[THUMB_BYTES + 32];
typedef struct {
    unsigned held[3], acquired, released, finished, notified, produced[3];
    unsigned fail_id, bad_photo, bad_thumbnail, alias;
    int32_t finish_error, result;
    AhvCameraRequest completed;
} Fixture;
static int32_t acquire(void *ctx, uintptr_t client, uint32_t id, AhvCameraDestination *d)
{
    Fixture *f = ctx; assert(client == 1 && id >= 1 && id <= 2);
    ++f->acquired;
    if (f->fail_id == id) return AHV_CAMERA_BRIDGE_IO_ERROR;
    assert(!f->held[id]); f->held[id] = 1;
    *d = (AhvCameraDestination){.port = 8, .surface = id, .descriptor = id + 10, .mapping = id + 20};
    if (id == 1) {
        d->format = 0x79757673u;
        d->yuyv = (AhvYuyvSurface){photo + 16, PHOTO_BYTES, 640, 480, 1280};
        if (f->bad_photo) d->yuyv.stride += 16;
    } else {
        d->format = 0x42475241u;
        d->bgra = (AhvBgraSurface){thumbnail + 16, THUMB_BYTES, 400, 300, 1600};
        if (f->bad_thumbnail) --d->bgra.bytes;
        if (f->alias) d->descriptor = 11;
    }
    return 0;
}
static void release(void *ctx, uintptr_t client, AhvCameraDestination *d)
{
    Fixture *f = ctx; assert(client == 1 && f->held[d->surface]);
    f->held[d->surface] = 0; ++f->released;
}
static int32_t finish(void *ctx, AhvCameraDestination *d, int produced)
{
    Fixture *f = ctx; assert(f->held[d->surface]); ++f->finished;
    f->produced[d->surface] = produced ? 1 : 2;
    return f->finish_error;
}
static int32_t complete(void *ctx, uintptr_t client, const AhvCameraRequest *r,
                         uint32_t port, int32_t result)
{
    Fixture *f = ctx; assert(client == 1 && port == 8 && f->held[r->surface_id]);
    assert(f->produced[r->surface_id]);
    if (!result) assert(f->produced[r->surface_id] == 1);
    f->completed = *r; f->result = result; ++f->notified;
    return 0;
}
static AhvCameraRequest photo_request(void)
{
    return (AhvCameraRequest){.callback = 17, .refcon = 19, .argument = 23,
        .surface_id = 1, .sensor_width = 640, .sensor_height = 480,
        .crop_width = 640, .crop_height = 480, .mode = 1};
}
static void init(Fixture *f, AhvCameraBridge *b)
{
    memset(f, 0, sizeof(*f)); memset(photo, 0xa5, sizeof(photo));
    memset(thumbnail, 0xa5, sizeof(thumbnail));
    AhvCameraBridgeIO io = {f, acquire, release, finish, complete};
    assert(!ahv_camera_bridge_init(b, &io));
}
static void guards(void)
{
    for (unsigned i = 0; i < 16; ++i) {
        assert(photo[i] == 0xa5 && photo[PHOTO_BYTES + 16 + i] == 0xa5);
        assert(thumbnail[i] == 0xa5 && thumbnail[THUMB_BYTES + 16 + i] == 0xa5);
    }
}
static void pixels(void)
{
    /* Independent packed pairs and row padding establish byte order. */
    uint8_t source[] = {85,76,255,76,0xaa,0xbb,128,0,128,255,0xcc,0xdd};
    uint8_t target[14], rgb[20]; memset(target, 0xa5, sizeof(target)); memset(rgb, 0xa5, sizeof(rgb));
    AhvYuyvSurface y = {target + 1, 12, 2, 2, 6};
    assert(!ahv_uyvy_to_yuyv(source, sizeof(source), 2, 2, 6, &y, 0));
    const uint8_t expected[] = {76,85,76,255,0xa5,0xa5,0,128,255,128,0xa5,0xa5};
    assert(!memcmp(target + 1, expected, sizeof(expected)) && target[0] == 0xa5 && target[13] == 0xa5);
    AhvBgraSurface bgra = {rgb + 1, 18, 2, 2, 10};
    assert(!ahv_yuyv_to_bgra_scaled(&y, &bgra));
    const uint8_t colors[] = {0,0,254,255,0,0,254,255,0xa5,0xa5,0,0,0,255,255,255,255,255};
    assert(!memcmp(rgb + 1, colors, sizeof(colors)) && rgb[0] == 0xa5 && rgb[19] == 0xa5);
    uint8_t before[14]; memcpy(before, target, sizeof(target));
    assert(ahv_uyvy_to_yuyv(source, 9, 2, 2, 6, &y, 0));
    assert(!memcmp(before, target, sizeof(target)));
    assert(!ahv_uyvy_to_yuyv(source, sizeof(source), 2, 2, 6, &y, 2));
    const uint8_t rotated[] = {255,128,0,128,0xa5,0xa5,76,85,76,255,0xa5,0xa5};
    assert(!memcmp(target + 1, rotated, sizeof(rotated)));
    assert(ahv_uyvy_to_yuyv(source, sizeof(source), 2, 2, 6, &y, 1));
    y.pixels = source; assert(ahv_uyvy_to_yuyv(source, sizeof(source), 2, 2, 6, &y, 0));
    y.pixels = target + 1; y.width = 3; assert(ahv_yuyv_to_bgra_scaled(&y, &bgra));
    y.width = 2; bgra.width = 3; assert(ahv_yuyv_to_bgra_scaled(&y, &bgra));
    bgra.width = 2; bgra.pixels = target + 1; assert(ahv_yuyv_to_bgra_scaled(&y, &bgra));
}
int main(void)
{
    pixels();
    for (unsigned y = 0; y < 480; ++y)
        for (unsigned x = 0; x < 640; x += 2) {
            unsigned i = y * 1280 + x * 2;
            capture[i] = capture[i + 2] = 128;
            capture[i + 1] = (uint8_t)(x / 4); capture[i + 3] = (uint8_t)((x + 1) / 4);
        }
    Fixture f; AhvCameraBridge b; init(&f, &b); AhvCameraRequest r = photo_request();
    r.sensor_width = r.crop_width = 1600;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_ARGUMENT && !f.acquired);
    r = photo_request(); assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 3));
    assert(f.notified == 1 && !f.result && !f.held[1] && b.delivered == 1);
    assert(!memcmp(&r, &f.completed, sizeof(r)));
    assert(photo[16] == 159 && photo[17] == 128 && photo[16 + 1276] == 0);
    AhvCameraTransferRequest t = {.source_id = 1, .destination_id = 2};
    assert(!ahv_camera_bridge_transfer(&b, 1, &t, sizeof(t)));
    assert(f.notified == 1 && f.acquired == f.released && !f.held[1] && !f.held[2]);
    assert(f.produced[1] == 2 && f.produced[2] == 1);
    assert(thumbnail[16] == 159 && thumbnail[16 + 399 * 4] == 0 &&
           thumbnail[16 + 299 * 1600 + 399 * 4 + 3] == 255);
    guards();

    init(&f, &b); t.flags = 8;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_UNSUPPORTED && !f.acquired);
    t.flags = 0; t.destination_id = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_ARGUMENT);
    t.destination_id = 2;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 47) == AHV_CAMERA_BRIDGE_ARGUMENT);
    f.fail_id = 2;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_IO_ERROR);
    assert(f.released == 1 && f.finished == 1 && !f.held[1] && !f.held[2]);
    init(&f, &b); f.bad_photo = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(f.acquired == f.released && !f.notified);
    init(&f, &b); f.bad_thumbnail = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(f.acquired == f.released && f.produced[2] == 2);
    init(&f, &b); f.alias = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_BUSY);
    assert(f.acquired == f.released);
    for (unsigned i = 0; i < sizeof(thumbnail); ++i) assert(thumbnail[i] == 0xa5);

    init(&f, &b); r = photo_request(); assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_BUSY && f.acquired == 1);
    ahv_camera_bridge_cancel(&b, 2, 0); assert(b.count == 1);
    ahv_camera_bridge_cancel(&b, 1, 0);
    assert(!b.count && f.result == AHV_CAMERA_BRIDGE_ABORTED && f.produced[1] == 2 && f.acquired == f.released);
    for (unsigned i = 0; i < sizeof(photo); ++i) assert(photo[i] == 0xa5);
    init(&f, &b); assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(ahv_camera_bridge_deliver(&b, capture, 1, 640, 480, 1280, 3) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(b.failed == 1 && !b.delivered && f.result == AHV_CAMERA_BRIDGE_ARGUMENT && f.produced[1] == 2);
    init(&f, &b); f.finish_error = AHV_CAMERA_BRIDGE_IO_ERROR;
    assert(ahv_camera_bridge_transfer(&b, 1, &t, 48) == AHV_CAMERA_BRIDGE_IO_ERROR);
    assert(f.acquired == f.released && !f.notified);
    guards();
    puts("camera still pixels, completion, cancellation and thumbnail ownership passed");
    return 0;
}
