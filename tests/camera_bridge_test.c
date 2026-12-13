/* SPDX-License-Identifier: MIT */
#include "camera_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
enum { BYTES = 304 * 400 * 4 };
static uint8_t output[7][BYTES + 32], input[640 * 480 * 2];
typedef struct {
    unsigned acquire, release, publish, complete, held[7], published[7];
    uint32_t ids[16], arguments[16], callbacks[16], refcons[16];
    int32_t results[16], acquire_error, publish_error, complete_error;
    unsigned invalid_surface, alias;
} Fixture;
static int32_t acquire(void *ctx, uintptr_t client, uint32_t id,
                        AhvCameraDestination *d)
{
    Fixture *f = ctx; assert(client && id >= 1 && id <= 7); ++f->acquire;
    if (f->acquire_error) return f->acquire_error;
    unsigned index = id - 1; assert(!f->held[index]); f->held[index] = 1;
    *d = (AhvCameraDestination){
        .bgra = {output[index] + 16, BYTES, 304, 400, 1216},
        .format = 0x42475241, .port = 0x1234, .surface = id,
        .descriptor = id + 100, .mapping = id + 200
    };
    if (f->invalid_surface) d->bgra.bytes--;
    if (f->alias) d->descriptor = 101;
    return 0;
}
static void release(void *ctx, uintptr_t client, AhvCameraDestination *d)
{
    Fixture *f = ctx; assert(client && f->held[d->surface - 1]);
    f->held[d->surface - 1] = 0; ++f->release;
}
static int32_t finish(void *ctx, AhvCameraDestination *d, int produced)
{
    Fixture *f = ctx; assert(f->held[d->surface - 1]); ++f->publish;
    f->published[d->surface - 1] = produced ? 1 : 2; return f->publish_error;
}
static int32_t complete(void *ctx, uintptr_t client, const AhvCameraRequest *r,
                         uint32_t port, int32_t status)
{
    Fixture *f = ctx; assert(client && port == 0x1234 && f->held[r->surface_id - 1]);
    assert(f->published[r->surface_id - 1]);
    if (!status) assert(f->published[r->surface_id - 1] == 1);
    unsigned n = f->complete++; assert(n < 16);
    f->ids[n] = r->surface_id; f->arguments[n] = r->argument;
    f->callbacks[n] = r->callback; f->refcons[n] = r->refcon;
    f->results[n] = status; return f->complete_error;
}
static AhvCameraRequest request(uint32_t id)
{
    return (AhvCameraRequest){.callback = 0x1000 + id, .refcon = 0x2000 + id,
        .argument = 0x3000 + id, .surface_id = id, .sensor_width = 400,
        .sensor_height = 304, .crop_width = 400, .crop_height = 304, .flags = 8};
}
static void init(AhvCameraBridge *b, Fixture *f)
{
    memset(f, 0, sizeof(*f)); memset(output, 0xa5, sizeof(output));
    AhvCameraBridgeIO io = {f, acquire, release, finish, complete};
    assert(!ahv_camera_bridge_init(b, &io));
}
int main(void)
{
    Fixture f; AhvCameraBridge b; init(&b, &f);
    for (unsigned id = 1; id <= 6; ++id) {
        AhvCameraRequest r = request(id);
        /* Odd message alignment is valid. */
        uint8_t unaligned[61]; memcpy(unaligned + 1, &r, 60);
        assert(!ahv_camera_bridge_submit(&b, id < 4 ? 1 : 2, unaligned + 1, 60));
    }
    AhvCameraRequest r = request(7);
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_BUSY);
    assert(f.acquire == 6 && !f.complete && b.count == 6);
    /* Independent neutral-chroma ramp: rotation is checked at the corners. */
    for (unsigned y = 0; y < 480; ++y)
        for (unsigned x = 0; x < 640; x += 2) {
            unsigned i = y * 1280 + x * 2;
            input[i] = input[i + 2] = 128;
            input[i + 1] = (uint8_t)(x / 4);
            input[i + 3] = (uint8_t)((x + 1) / 4);
        }
    assert(!ahv_camera_bridge_deliver(&b, input, sizeof(input), 640, 480, 1280, 3));
    assert(f.ids[0] == 1 && f.arguments[0] == 0x3001 &&
           f.callbacks[0] == 0x1001 && f.refcons[0] == 0x2001 && !f.results[0]);
    assert(output[0][16] == 159 && output[0][16 + 399 * 1216] == 0);
    for (unsigned i = 0; i < 16; ++i)
        assert(output[0][i] == 0xa5 && output[0][BYTES + 16 + i] == 0xa5);
    ahv_camera_bridge_cancel(&b, 1, AHV_CAMERA_BRIDGE_ABORTED);
    assert(b.count == 3 && b.cancelled == 2 && f.ids[1] == 2 && f.ids[2] == 3);
    assert(!ahv_camera_bridge_deliver(&b, input, sizeof(input), 640, 480, 1280, 3));
    assert(f.ids[3] == 4);
    ahv_camera_bridge_cancel(&b, 0, 0);
    assert(!b.count && f.acquire == f.release && b.delivered == 2 && b.cancelled == 4);
    for (unsigned i = 0; i < 7; ++i) assert(!f.held[i]);

    init(&b, &f); r = request(1);
    assert(ahv_camera_bridge_submit(&b, 1, &r, 59) == AHV_CAMERA_BRIDGE_ARGUMENT);
    r.callback_hi = 1;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_ARGUMENT);
    r = request(1); r.mode = 1;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_UNSUPPORTED);
    r = request(1); r.crop_x = 1;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(!f.acquire);
    r = request(1); f.acquire_error = AHV_CAMERA_BRIDGE_IO_ERROR;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_IO_ERROR);
    assert(!f.release && !b.count);
    f.acquire_error = 0; f.invalid_surface = 1;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(f.release == 1 && !f.complete);
    f.invalid_surface = 0;
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(ahv_camera_bridge_submit(&b, 2, &r, 60) == AHV_CAMERA_BRIDGE_BUSY);
    r = request(2); f.alias = 1;
    assert(ahv_camera_bridge_submit(&b, 2, &r, 60) == AHV_CAMERA_BRIDGE_BUSY);
    assert(!f.held[1] && b.count == 1);
    assert(ahv_camera_bridge_deliver(&b, input, 1, 640, 480, 1280, 3) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(b.failed == 1 && f.results[0] == AHV_CAMERA_BRIDGE_ARGUMENT &&
           f.publish == 1 && f.published[0] == 2);
    for (unsigned i = 0; i < BYTES + 32; ++i) assert(output[0][i] == 0xa5);
    f.alias = 0; r = request(1);
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    f.publish_error = AHV_CAMERA_BRIDGE_IO_ERROR; f.complete_error = AHV_CAMERA_BRIDGE_IO_ERROR;
    assert(ahv_camera_bridge_deliver(&b, input, sizeof(input), 640, 480, 1280, 3) == AHV_CAMERA_BRIDGE_IO_ERROR);
    assert(b.failed == 2 && b.notify_failed == 1 && !b.delivered && !b.count);
    assert(!f.held[0] && f.results[1] == AHV_CAMERA_BRIDGE_IO_ERROR);
    puts("camera bridge ownership, completion and failure tests passed");
}
