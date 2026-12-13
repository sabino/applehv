/* SPDX-License-Identifier: MIT */
#include "camera_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { CAPTURE_BYTES = 640 * 480 * 2, SLOT_BYTES = 0x400000 };
static uint8_t capture[CAPTURE_BYTES], slots[8][SLOT_BYTES + 32];
static unsigned video_luma(unsigned value) { return 16 + ((uint8_t)value * 219u + 127) / 255; }
static int close_luma(unsigned actual, unsigned expected)
{
    int difference = (int)actual - (uint8_t)expected;
    return difference >= -2 && difference <= 2;
}
typedef struct {
    unsigned held[8], acquired, released, finished, notified, bad_geometry, bgra, bgra_still, stock_still;
    unsigned produced[8];
    int32_t last_result;
} Fixture;
static int32_t acquire(void *context, uintptr_t client, uint32_t id,
                        AhvCameraDestination *d)
{
    Fixture *f = context;
    assert(client == 1 && id >= 1 && id <= 8 && !f->held[id - 1]);
    ++f->acquired; f->held[id - 1] = 1;
    uint32_t width = 400, height = 304, stride = f->bgra ? 1600 : 832;
    uint32_t format = f->bgra ? 0x42475241 : 0x79757673;
    if (id == 7) { width = 640; height = 480; stride = 1280; format = 0x79757673; }
    if (id == 7 && f->bgra_still) { stride = 2560; format = 0x42475241; }
    if (id == 7 && f->stock_still) { width = 1600; height = 1200; stride = 3200; }
    if (id == 8) { width = 512; height = 384; stride = 2048; format = 0x42475241; }
    if (f->bad_geometry) width = 304;
    *d = (AhvCameraDestination){
        .bgra = {slots[id - 1] + 16, stride * height, width, height, stride},
        .format = format, .port = 8, .surface = id,
        .descriptor = id + 10, .mapping = id + 20
    };
    return 0;
}
static void release(void *context, uintptr_t client, AhvCameraDestination *d)
{
    Fixture *f = context; assert(client == 1 && f->held[d->surface - 1]);
    f->held[d->surface - 1] = 0; ++f->released;
}
static int32_t finish(void *context, AhvCameraDestination *d, int produced)
{
    Fixture *f = context; assert(f->held[d->surface - 1]);
    ++f->finished; f->produced[d->surface - 1] = produced ? 1 : 2;
    return 0;
}
static int32_t complete(void *context, uintptr_t client, const AhvCameraRequest *r,
                         uint32_t port, int32_t result)
{
    Fixture *f = context;
    assert(client == 1 && port == 8 && f->held[r->surface_id - 1]);
    assert(f->produced[r->surface_id - 1] == (result ? 2u : 1u));
    ++f->notified; f->last_result = result;
    return 0;
}
static void init(Fixture *f, AhvCameraBridge *b)
{
    memset(f, 0, sizeof(*f)); memset(slots, 0xa5, sizeof(slots));
    AhvCameraBridgeIO io = {f, acquire, release, finish, complete};
    assert(!ahv_camera_bridge_init_stream(b, &io, AHV_CAMERA_STREAM_H1ISP));
    AhvCameraBridge before = *b;
    assert(ahv_camera_bridge_init_stream(b, &io, (AhvCameraStream)2));
    assert(!memcmp(&before, b, sizeof(before)));
}
static AhvCameraRequest request(uint32_t id, uint32_t mode)
{
    uint32_t width = mode ? 640 : 400, height = mode ? 480 : 304;
    return (AhvCameraRequest){.callback = 17, .refcon = 19, .argument = 23,
        .surface_id = id, .sensor_width = width, .sensor_height = height,
        .crop_width = width, .crop_height = height, .mode = mode};
}
static void guard(uint32_t id, uint32_t bytes)
{
    for (unsigned n = 0; n < 16; ++n) {
        assert(slots[id - 1][n] == 0xa5);
        assert(slots[id - 1][16 + bytes + n] == 0xa5);
    }
}
static void reduction(void)
{
    /* Non-integral reduction picks luma from separate source chroma pairs.
     * The resulting 4:2:2 pair uses their rounded average, not stale chroma. */
    uint8_t source[] = {
        10,1,20,2,30,3,40,4,50,5,60,6,0xcc,0xcc,0xcc,0xcc,
        70,11,80,12,90,13,100,14,110,15,120,16,0xcc,0xcc,0xcc,0xcc
    };
    uint8_t output[14]; memset(output, 0xa5, sizeof(output));
    AhvYuyvSurface y = {output + 1, 12, 4, 1, 12};
    const uint8_t expected[] = {1,10,2,20,4,40,5,50,0xa5,0xa5,0xa5,0xa5};
    assert(!ahv_uyvy_to_yuyv_scaled(source, sizeof(source), 6, 2, 16, &y, 0));
    assert(!memcmp(output + 1, expected, sizeof(expected)) && output[0] == 0xa5 && output[13] == 0xa5);
    assert(!ahv_uyvy_to_yuyv_scaled(source, sizeof(source), 6, 2, 16, &y, 2));
    const uint8_t rotated[] = {16,110,15,120,13,80,12,90};
    assert(!memcmp(output + 1, rotated, sizeof(rotated)));
    uint8_t saved[14]; memcpy(saved, output, sizeof(output));
    assert(ahv_uyvy_to_yuyv_scaled(source, 27, 6, 2, 16, &y, 0));
    assert(!memcmp(saved, output, sizeof(output)));
    assert(ahv_uyvy_to_yuyv_scaled(source, sizeof(source), 6, 2, 16, &y, 1));
    y.width = 3;
    assert(ahv_uyvy_to_yuyv_scaled(source, sizeof(source), 6, 2, 16, &y, 0));
    y.width = 8;
    assert(ahv_uyvy_to_yuyv_scaled(source, sizeof(source), 6, 2, 16, &y, 0));
    y.width = 4; y.pixels = source;
    assert(ahv_uyvy_to_yuyv_scaled(source, sizeof(source), 6, 2, 16, &y, 0));
    uint8_t neutral[] = {128,0,128,255,128,90,128,180};
    uint8_t rgb[10]; memset(rgb, 0xa5, sizeof(rgb));
    AhvBgraSurface bgra = {rgb + 1, 8, 2, 1, 8};
    assert(!ahv_uyvy_to_bgra_scaled(neutral, sizeof(neutral), 4, 1, 8, &bgra, 0));
    const uint8_t colors[] = {0,0,0,255,90,90,90,255};
    assert(!memcmp(rgb + 1, colors, 8) && rgb[0] == 0xa5 && rgb[9] == 0xa5);
    assert(ahv_uyvy_to_bgra_scaled(neutral, sizeof(neutral), 4, 1, 8, 0, 0));
    bgra.bytes = 7;
    assert(ahv_uyvy_to_bgra_scaled(neutral, sizeof(neutral), 4, 1, 8, &bgra, 0));
}
int main(void)
{
    reduction();
    for (unsigned y = 0; y < 480; ++y)
        for (unsigned x = 0; x < 640; x += 2) {
            unsigned i = y * 1280 + x * 2;
            capture[i] = capture[i + 2] = 128;
            capture[i + 1] = (uint8_t)(x + y);
            capture[i + 3] = (uint8_t)(x + y + 1);
        }
    Fixture f; AhvCameraBridge b; init(&f, &b);
    AhvCameraRequest r = request(1, 0); r.flags = 8;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_UNSUPPORTED && !f.acquired);
    r = request(7, 1); r.sensor_width = r.crop_width = 1600;
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_ARGUMENT && !f.acquired);
    f.bad_geometry = 1; r = request(1, 0);
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(f.acquired == f.released && !f.notified);
    f.bad_geometry = 0;
    for (unsigned id = 1; id <= 6; ++id) {
        r = request(id, 0); assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    }
    r = request(7, 1);
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_BUSY && b.count == 6);
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 0));
    assert(f.notified == 1 && !f.last_result && b.count == 5);
    uint8_t *preview = slots[0] + 16;
    assert(preview[0] == 16 && preview[1] == 128 && preview[2] == video_luma(1) && preview[3] == 128);
    assert(preview[303 * 832 + 798] == video_luma(638 + 478));
    for (unsigned row = 0; row < 304; ++row)
        for (unsigned col = 800; col < 832; ++col) assert(preview[row * 832 + col] == 0xa5);
    guard(1, 832 * 304);
    ahv_camera_bridge_cancel(&b, 0, 0);
    assert(!b.count && f.acquired == f.released && f.notified == 6);
    init(&f, &b); f.bgra = 1; r = request(1, 0);
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 0));
    assert(slots[0][16 + 399 * 4] == (uint8_t)638 && slots[0][16 + 3] == 255);
    guard(1, 1600 * 304);
    init(&f, &b); r = request(7, 1);
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 2));
    assert(slots[6][16] == video_luma(639 + 479));
    AhvCameraTransferRequest transfer = {.source_id = 7, .destination_id = 8};
    assert(!ahv_camera_bridge_transfer(&b, 1, &transfer, 48));
    assert(close_luma(slots[7][16],639 + 479));
    assert(close_luma(slots[7][16 + 383 * 2048 + 511 * 4],2));
    assert(f.acquired == f.released && !b.count && f.notified == 1);
    guard(7, CAPTURE_BYTES); guard(8, 512 * 384 * 4);
    init(&f, &b); f.bgra_still = 1; r = request(7, 1);
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 0));
    assert(slots[6][16] == 0 && slots[6][16 + 639 * 4] == (uint8_t)639);
    assert(!ahv_camera_bridge_transfer(&b, 1, &transfer, 48));
    assert(slots[7][16 + 383 * 2048 + 511 * 4] == (uint8_t)(638 + 478));
    assert(slots[7][16 + 3] == 255 && f.acquired == f.released);
    guard(7, 640 * 480 * 4); guard(8, 512 * 384 * 4);
    init(&f, &b); f.stock_still = 1; r = request(7, 1);
    /* A stock-sized surface cannot silently satisfy a VGA-sized request. */
    assert(ahv_camera_bridge_submit(&b, 1, &r, 60) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(f.acquired == f.released);
    r.sensor_width = r.crop_width = 1600;
    r.sensor_height = r.crop_height = 1200;
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 0));
    assert(slots[6][16] == 16 && slots[6][16 + 1598 * 2] == video_luma(639));
    assert(slots[6][16 + 1199 * 3200 + 1598 * 2] == video_luma(639 + 479));
    assert(!ahv_camera_bridge_transfer(&b, 1, &transfer, 48));
    assert(f.acquired == f.released && f.notified == 1);
    guard(7, 1600 * 1200 * 2); guard(8, 512 * 384 * 4);
    /* 7E18 leaves LayerID uninitialized for a synchronous plain transfer.
     * It is irrelevant unless compositor flags request its use. Check the
     * rotated native preview, still, thumbnail and allocation guards together. */
    init(&f, &b); r = request(1, 0);
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 2));
    preview = slots[0] + 16;
    assert(preview[0] == video_luma(639 + 479));
    assert(preview[798] == video_luma(1 + 479));
    assert(preview[303 * 832] == video_luma(639 + 1));
    assert(preview[303 * 832 + 798] == video_luma(2));
    guard(1, 832 * 304);
    f.stock_still = 1; r = request(7, 1);
    r.sensor_width = r.crop_width = 1600;
    r.sensor_height = r.crop_height = 1200;
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(!ahv_camera_bridge_deliver(&b, capture, sizeof(capture), 640, 480, 1280, 2));
    assert(slots[6][16] == video_luma(639 + 479));
    assert(slots[6][16 + 1199 * 3200 + 1598 * 2] == 16);
    for (unsigned i = 0; i < 3; ++i) {
        transfer.layer = i == 0 ? 0 : i == 1 ? 0xffffffffu : 0x12345678u;
        assert(!ahv_camera_bridge_transfer(&b, 1, &transfer, 48));
        assert(close_luma(slots[7][16], 639 + 479));
        assert(close_luma(slots[7][16 + 383 * 2048 + 511 * 4], 2));
    }
    assert(f.acquired == f.released && !b.count && f.notified == 2);
    guard(7, 1600 * 1200 * 2); guard(8, 512 * 384 * 4);
    unsigned acquired = f.acquired;
    transfer.flags = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &transfer, 48) == AHV_CAMERA_BRIDGE_UNSUPPORTED);
    transfer.flags = 0; transfer.callback = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &transfer, 48) == AHV_CAMERA_BRIDGE_UNSUPPORTED);
    transfer.callback = 0; transfer.swap = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &transfer, 48) == AHV_CAMERA_BRIDGE_UNSUPPORTED);
    transfer.swap = 0; transfer.framebuffer = 1;
    assert(ahv_camera_bridge_transfer(&b, 1, &transfer, 48) == AHV_CAMERA_BRIDGE_UNSUPPORTED);
    transfer.framebuffer = 0;
    assert(ahv_camera_bridge_transfer(&b, 1, &transfer, 47) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(f.acquired == acquired);
    assert(!ahv_camera_bridge_init_stream(&b, &b.io, AHV_CAMERA_STREAM_LEGACY));
    assert(ahv_camera_bridge_transfer(&b, 1, &transfer, 48) == AHV_CAMERA_BRIDGE_UNSUPPORTED);
    assert(f.acquired == acquired); /* legacy reserved-word policy unchanged */
    init(&f, &b); r = request(1, 0);
    assert(!ahv_camera_bridge_submit(&b, 1, &r, 60));
    assert(ahv_camera_bridge_deliver(&b, capture, 1, 640, 480, 1280, 0) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(f.acquired == f.released && f.last_result == AHV_CAMERA_BRIDGE_ARGUMENT && b.failed == 1);
    puts("native H1ISP landscape preview, padded YUYV, six-buffer ownership and thumbnail tests passed");
    return 0;
}
