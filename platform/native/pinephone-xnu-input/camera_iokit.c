/* SPDX-License-Identifier: MIT */
/* The sensor/CSI/DMA/conversion code is shared. This adapter uses numeric ABI
 * facts generated only after checking the original kernel and method guards. */
#include "camera_backend.h"
#include "camera_bridge.h"
#include "camera_memory.h"
#include "camera_sensor.h"
#include "camera_abi.h"

#define WORD(p, o) (*(uint32_t *)((uintptr_t)(p) + (o)))
#define CALL(a, type) ((type)(uintptr_t)(a))
#define METHOD(p, o, type) CALL(WORD(WORD(p, 0), o), type)
typedef uintptr_t (*MapDevice)(uintptr_t, uintptr_t, uintptr_t, uint32_t);
static AhvCameraPrint print;
static MapDevice original_map;
static void *provider, *sensor, *gate, *timer;
static AhvCameraBridge bridge;
static uint32_t timer_armed, capturing, failed, requests, notifications;
static uint64_t last_activity, first_frame;
enum { LOCKED = 1, PREPARED = 2, CLIENT_HELD = 4 };

static void release_object(void *object)
{
    if (object) METHOD(object, AHV_CAMERA_RELEASE_SLOT,
                       void (*)(void *))(object);
}
static void retain_object(void *object)
{
    METHOD(object, AHV_CAMERA_RETAIN_SLOT, void (*)(void *))(object);
}
static void *find_service(const char *name)
{
    void *matching = CALL(AHV_CAMERA_MATCHING,
                         void *(*)(const char *, uint32_t))(name, 0);
    uint32_t timeout[2] = {0, 0};
    return matching ? CALL(AHV_CAMERA_WAIT_SERVICE,
                           void *(*)(void *, void *))(matching, timeout) : 0;
}
static int table_word(void *context, uint32_t physical, uint32_t *value)
{
    (void)context;
    if (physical < 0x50000000u || physical >= 0x57400000u ||
        (physical & 3u)) return -1;
    *value = *(volatile uint32_t *)(uintptr_t)(physical + 0x70000000u);
    return 0;
}
static uintptr_t map_ring(uintptr_t va, uintptr_t pa, uintptr_t end, uint32_t prot)
{
    if (pa != 0x59000000u || end != 0x59300000u)
        return original_map(va, pa, end, prot);
    uint32_t ttbr1, ttbcr, sctlr;
    __asm__ volatile("mrc p15,0,%0,c2,c0,1" : "=r"(ttbr1));
    __asm__ volatile("mrc p15,0,%0,c2,c0,2" : "=r"(ttbcr));
    __asm__ volatile("mrc p15,0,%0,c1,c0,0" : "=r"(sctlr));
    int rc = prot == 3 ? ahv_camera_check_cached_ring(
        table_word, 0, ttbr1, ttbcr, sctlr, va) : -1;
    print("AppleHV camera memory: cached=%u error=%d va=%08x pa=%08x ttbr1=%08x\n",
          !rc, rc, (uint32_t)va, (uint32_t)pa, ttbr1);
    return rc ? 0 : va + (end - pa);
}
static int32_t finish(void *context, AhvCameraDestination *dest, int produced)
{
    (void)context;
    if (produced) {
        uintptr_t first = (uintptr_t)dest->bgra.pixels & ~(uintptr_t)63;
        uintptr_t end = (uintptr_t)dest->bgra.pixels + dest->bgra.bytes;
        __asm__ volatile("dsb sy" ::: "memory");
        for (uintptr_t line = first; line < end; line += 64)
            __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(line) : "memory");
        __asm__ volatile("dsb sy" ::: "memory");
    }
    int32_t rc = 0;
    if (dest->ownership & PREPARED) {
        rc = METHOD(dest->descriptor, AHV_CAMERA_COMPLETE_SLOT,
                    int32_t (*)(uintptr_t, uint32_t))(
                        dest->descriptor, AHV_CAMERA_DIRECTION);
        dest->ownership &= ~PREPARED;
    }
    if (dest->ownership & LOCKED) {
#if AHV_CAMERA_IOSURFACE
        int32_t unlock = METHOD(dest->surface, AHV_CAMERA_UNLOCK_SLOT,
                               int32_t (*)(uintptr_t, uint32_t, void *))(
                                   dest->surface, AHV_CAMERA_LOCK_FLAGS, 0);
#else
        int32_t unlock = METHOD(dest->surface, AHV_CAMERA_UNLOCK_SLOT,
                               int32_t (*)(uintptr_t, uint32_t))(
                                   dest->surface, 0);
#endif
        if (!rc) rc = unlock;
        dest->ownership &= ~LOCKED;
    }
    return rc;
}
static void release(void *context, uintptr_t client, AhvCameraDestination *dest)
{
    (void)finish(context, dest, 0);
    release_object((void *)dest->mapping);
    if (dest->surface)
        METHOD(dest->surface, AHV_CAMERA_SURFACE_RELEASE_SLOT,
               void (*)(uintptr_t))(dest->surface);
    if (dest->ownership & CLIENT_HELD) release_object((void *)client);
    *dest = (AhvCameraDestination){0};
}
static int32_t acquire(void *context, uintptr_t client, uint32_t id,
                       AhvCameraDestination *dest)
{
    if (!WORD(client, 0x88) || WORD(client, 0x78) != (uintptr_t)provider ||
        !*(uint8_t *)(client + 0x7c)) return AHV_CAMERA_BRIDGE_ARGUMENT;
    uintptr_t root = WORD(provider, 0x54), surface;
#if AHV_CAMERA_IOSURFACE
    void *task = CALL(AHV_CAMERA_CURRENT_TASK, void *(*)(void))();
    surface = METHOD(root, AHV_CAMERA_LOOKUP_SLOT,
                     uintptr_t (*)(uintptr_t, uint32_t, void *))(root, id, task);
#else
    surface = METHOD(root, AHV_CAMERA_LOOKUP_SLOT,
                     uintptr_t (*)(uintptr_t, uint32_t))(root, id);
#endif
    if (!surface) return AHV_CAMERA_BRIDGE_ARGUMENT;
    *dest = (AhvCameraDestination){.surface = surface,
        .format = WORD(surface, AHV_CAMERA_FORMAT_OFFSET),
        .port = WORD(client, 0x88)};
    dest->bgra = (AhvBgraSurface){0, WORD(surface, AHV_CAMERA_BYTES_OFFSET),
        WORD(surface, AHV_CAMERA_WIDTH_OFFSET), WORD(surface, AHV_CAMERA_HEIGHT_OFFSET),
        WORD(surface, AHV_CAMERA_STRIDE_OFFSET)};
    const AhvBgraSurface *s = &dest->bgra;
    int preview = dest->format == 0x42475241 && s->width == 304 &&
        s->height == 400 && s->stride == 1216 && s->bytes >= 486400 && s->bytes <= 0x80000;
    int thumbnail = dest->format == 0x42475241 && s->width == 400 &&
        s->height == 300 && s->stride == 1600 && s->bytes >= 480000 && s->bytes <= 0x80000;
    if (AHV_CAMERA_STREAM_PROFILE == AHV_CAMERA_STREAM_H1ISP) {
        uint32_t bpp = dest->format == 0x79757673 ? 2u : 4u;
        preview = (dest->format == 0x79757673 || dest->format == 0x42475241) &&
            s->width == 400 && s->height == 304 && s->stride >= 400 * bpp &&
            s->stride < 400 * bpp + 64 && s->bytes >= s->stride * 304 && s->bytes <= 0x80000;
        thumbnail = dest->format == 0x42475241 && s->width == 512 &&
            s->height == 384 && s->stride == 2048 && s->bytes >= 786432 && s->bytes <= 0x100000;
    }
    int still = dest->format == 0x79757673 && s->width == 640 &&
        s->height == 480 && s->stride == 1280 && s->bytes >= 614400 && s->bytes <= 0x100000;
    if (AHV_CAMERA_STREAM_PROFILE == AHV_CAMERA_STREAM_H1ISP && dest->format == 0x42475241 &&
        s->width == 640 && s->height == 480 && s->stride == 2560 &&
        s->bytes >= 1228800 && s->bytes <= 0x140000) still = 1;
    if (AHV_CAMERA_STREAM_PROFILE == AHV_CAMERA_STREAM_H1ISP && dest->format == 0x79757673 &&
        s->width == 1600 && s->height == 1200 && s->stride >= 3200 && s->stride < 3264 &&
        s->bytes >= s->stride * 1200 && s->bytes <= 0x400000) still = 1;
    int32_t rc = AHV_CAMERA_BRIDGE_ARGUMENT;
    if (!preview || requests <= 8)
        print("AppleHV camera destination: id=%u format=%08x size=%ux%u stride=%u bytes=%u\n",
              id, dest->format, s->width, s->height, s->stride, (unsigned)s->bytes);
    if (!preview && !thumbnail && !still) goto failed;
#if AHV_CAMERA_IOSURFACE
    rc = METHOD(surface, AHV_CAMERA_LOCK_SLOT,
                int32_t (*)(uintptr_t, uint32_t, void *))(
                    surface, AHV_CAMERA_LOCK_FLAGS, 0);
    if (rc) goto failed;
    dest->ownership |= LOCKED;
    dest->descriptor = METHOD(surface, AHV_CAMERA_DESCRIPTOR_SLOT,
                              uintptr_t (*)(uintptr_t, void *))(surface, 0);
#else
    rc = METHOD(surface, AHV_CAMERA_LOCK_SLOT,
                int32_t (*)(uintptr_t, uint32_t))(surface, AHV_CAMERA_LOCK_FLAGS);
    /* The older ABI increments its pin count before a fallible operation. */
    dest->ownership |= LOCKED;
    if (rc) goto failed;
    dest->descriptor = METHOD(surface, AHV_CAMERA_DESCRIPTOR_SLOT,
                              uintptr_t (*)(uintptr_t))(surface);
#endif
    if (!dest->descriptor || CALL(AHV_CAMERA_DESCRIPTOR_LENGTH,
        uint32_t (*)(uintptr_t))(dest->descriptor) < s->bytes) {
        rc = AHV_CAMERA_BRIDGE_ARGUMENT; goto failed;
    }
    rc = METHOD(dest->descriptor, AHV_CAMERA_PREPARE_SLOT,
                int32_t (*)(uintptr_t, uint32_t))(dest->descriptor, AHV_CAMERA_DIRECTION);
    if (rc) goto failed;
    dest->ownership |= PREPARED;
    dest->mapping = CALL(AHV_CAMERA_DESCRIPTOR_MAP,
                         uintptr_t (*)(uintptr_t, uint32_t))(dest->descriptor, 0);
    if (!dest->mapping) { rc = AHV_CAMERA_BRIDGE_IO_ERROR; goto failed; }
    dest->bgra.pixels = (volatile uint8_t *)CALL(AHV_CAMERA_MAPPING_ADDRESS,
        uintptr_t (*)(uintptr_t))(dest->mapping);
    if (!dest->bgra.pixels) { rc = AHV_CAMERA_BRIDGE_IO_ERROR; goto failed; }
    retain_object((void *)client);
    dest->ownership |= CLIENT_HELD;
    return 0;
failed:
    print("AppleHV camera acquire: error=%08x ownership=%u\n", (uint32_t)rc, dest->ownership);
    release(context, client, dest);
    return rc;
}
static int32_t complete(void *context, uintptr_t client,
                        const AhvCameraRequest *request, uint32_t port, int32_t result)
{
    (void)context; (void)client;
    uint32_t reference[8] = {0}, argument = request->argument;
    CALL(AHV_CAMERA_ASYNC_REFERENCE, void (*)(uint32_t *, uint32_t, uint32_t, uint32_t))(
        reference, port, request->callback, request->refcon);
    int32_t rc = CALL(AHV_CAMERA_ASYNC_RESULT,
                      int32_t (*)(uint32_t *, int32_t, uint32_t *, uint32_t))(
                          reference, result, &argument, 1);
    if (++notifications <= 8 || request->mode)
        print("AppleHV camera complete: count=%u surface=%u mode=%u result=%08x notify=%08x\n",
              notifications, request->surface_id, request->mode, (uint32_t)result, (uint32_t)rc);
    return rc;
}
static int32_t stop(int32_t reason)
{
    if (timer) CALL(AHV_CAMERA_CANCEL_TIMER, void (*)(void *))(timer);
    timer_armed = 0;
    int32_t rc = capturing ? ahv_camera_backend_end() : 0;
    if (!rc) capturing = 0;
    if (rc) failed = 1;
    ahv_camera_bridge_cancel(&bridge, 0, reason);
    return rc;
}
static int32_t arm_timer(void)
{
    int32_t rc = CALL(AHV_CAMERA_SET_TIMER, int32_t (*)(void *, uint32_t))(timer, 1000);
    if (!rc) timer_armed = 1;
    return rc;
}
static void tick(void *owner, void *sender)
{
    (void)owner; (void)sender;
    timer_armed = 0;
    if (!capturing) {
        if (!bridge.count) return;
        if (ahv_camera_backend_begin()) { failed = 1; (void)stop(AHV_CAMERA_BRIDGE_IO_ERROR); return; }
        capturing = 1;
    }
    if (!bridge.count && ahv_camera_backend_ticks() - last_activity >= 72000000u) {
        (void)stop(AHV_CAMERA_BRIDGE_ABORTED); return;
    }
    AhvCapturedFrame frame;
    int rc = ahv_camera_backend_poll(&frame);
    if (rc < 0) { failed = 1; (void)stop(AHV_CAMERA_BRIDGE_IO_ERROR); return; }
    if (!rc) {
        int delivered = bridge.count != 0;
        rc = delivered ? ahv_camera_bridge_deliver(&bridge, frame.pixels,
            frame.bytes, frame.width, frame.height, frame.stride,
            AHV_CAMERA_FRAME_QUARTER_TURNS) : 0;
        if (!rc && delivered) {
            last_activity = ahv_camera_backend_ticks();
            if (!first_frame) first_frame = last_activity;
            if (bridge.delivered <= 3 || !(bridge.delivered % 30))
                print("AppleHV camera frames: delivered=%u sequence=%u elapsed_ticks=%u queue=%u\n",
                      bridge.delivered, frame.sequence, (uint32_t)(last_activity-first_frame), bridge.count);
        }
        int released = ahv_camera_backend_release(frame.index);
        if (rc || released) { failed = 1; (void)stop(AHV_CAMERA_BRIDGE_IO_ERROR); return; }
    }
    rc = arm_timer();
    if (rc) { failed = 1; (void)stop(rc); }
}
static int32_t submit(void *owner, void *client, void *request, void *size, void *unused)
{
    (void)owner; (void)unused;
    if (failed) return AHV_CAMERA_BRIDGE_UNSUPPORTED;
    if (!*(uint8_t *)((uintptr_t)client + 0x7c)) return AHV_CAMERA_BRIDGE_ABORTED;
    int32_t rc = ahv_camera_bridge_submit(&bridge, (uintptr_t)client, request, (uintptr_t)size);
    if (!rc) {
        last_activity = ahv_camera_backend_ticks();
        if (!timer_armed) rc = arm_timer();
    }
    if (rc && bridge.count) (void)stop(rc);
    return rc;
}
static int32_t run(void *action, void *client, const void *request, uintptr_t size)
{
    return METHOD(gate, AHV_CAMERA_RUN_ACTION_SLOT,
        int32_t (*)(void *, void *, void *, const void *, uintptr_t, void *))(
            gate, action, client, request, size, 0);
}
int32_t ahv_camera_iokit_capture(void *client, const void *request, uint32_t bytes)
{
    if (++requests <= 8) print("AppleHV camera capture: request=%u bytes=%u client=%p\n", requests, bytes, client);
    return run(submit, client, request, bytes);
}
static int32_t transfer(void *owner, void *client, void *request, void *size, void *unused)
{
    (void)owner; (void)unused;
    if (!*(uint8_t *)((uintptr_t)client + 0x7c)) return AHV_CAMERA_BRIDGE_ABORTED;
    int32_t rc = ahv_camera_bridge_transfer(&bridge, (uintptr_t)client, request, (uintptr_t)size);
    print("AppleHV camera thumbnail: result=%08x bytes=%u\n", (uint32_t)rc, (uint32_t)(uintptr_t)size);
    if (request && (uintptr_t)size == sizeof(AhvCameraTransferRequest)) {
        AhvCameraTransferRequest r;
        for (size_t i = 0; i < sizeof(r); ++i)
            ((uint8_t *)&r)[i] = ((const uint8_t *)request)[i];
        print("AppleHV camera transfer: source=%u destination=%u framebuffer=%08x "
              "swap=%08x layer=%08x flags=%08x async=%u\n",
              r.source_id, r.destination_id, r.framebuffer, r.swap, r.layer,
              r.flags, !!(r.callback || r.callback_hi || r.refcon ||
                          r.refcon_hi || r.argument || r.argument_hi));
    }
    return rc;
}
int32_t ahv_camera_iokit_transfer(void *client, const void *request, uint32_t bytes)
{
    return run(transfer, client, request, bytes);
}
static int32_t abort_requests(void *owner, void *client, void *a, void *b, void *c)
{
    (void)owner; (void)a; (void)b; (void)c;
    ahv_camera_bridge_cancel(&bridge, (uintptr_t)client, AHV_CAMERA_BRIDGE_ABORTED);
    last_activity = ahv_camera_backend_ticks();
    return 0;
}
int32_t ahv_camera_iokit_abort(void *client) { return run(abort_requests, client, 0, 0); }
static int32_t close_client(void *owner, void *client, void *a, void *b, void *c)
{
    (void)owner; (void)a; (void)b; (void)c;
    int active = *(uint8_t *)((uintptr_t)client + 0x7c);
    *(uint8_t *)((uintptr_t)client + 0x7c) = 0;
    (void)abort_requests(0, client, 0, 0, 0);
    if (!bridge.count) (void)stop(AHV_CAMERA_BRIDGE_ABORTED);
    return active;
}
int32_t ahv_camera_iokit_close(void *client)
{
    if (run(close_client, client, 0, 0)) {
        METHOD(client, 0x178, void (*)(void *, void *))(client, provider);
        METHOD(client, 0x1d4, void (*)(void *, void *))(client, provider);
    }
    return 0;
}
#if AHV_CAMERA_STREAM_PROFILE == 1
typedef struct {
    uint32_t address, bits, value, mask, writing;
} SensorOperation;
static int sensor_register_read(void *context, uint16_t reg, uint8_t *value)
{
    (void)context;
    if (!capturing) {
        if (ahv_camera_backend_begin()) {
            failed = 1;
            /* begin may have failed during restoration. Check it explicitly. */
            if (ahv_camera_backend_end()) capturing = 1;
            return -1;
        }
        capturing = 1;
    }
    last_activity = ahv_camera_backend_ticks();
    if (!timer_armed && arm_timer()) return -1;
    return ahv_camera_backend_sensor_read(reg, value);
}
static int sensor_register_write(void *context, uint16_t reg, uint8_t value)
{
    (void)context;
    return ahv_camera_backend_sensor_write(reg, value);
}
static int32_t sensor_control(void *owner, void *object, void *request, void *size, void *unused)
{
    (void)owner; (void)unused;
    if (object != sensor || !request || (uintptr_t)size != sizeof(SensorOperation))
        return AHV_CAMERA_BRIDGE_ARGUMENT;
    if (failed) return AHV_CAMERA_BRIDGE_IO_ERROR;
    SensorOperation *op = request;
    AhvCameraSensorIO io = {0, sensor_register_read, sensor_register_write};
    int rc = op->writing ? ahv_camera_sensor_write_variable(&io, op->address,
        op->bits, op->value, op->mask) : ahv_camera_sensor_read_variable(&io,
        op->address, op->bits, &op->value);
    print("AppleHV camera control: write=%u address=%08x bits=%u value=%u result=%d\n",
          op->writing, op->address, op->bits, op->value, rc);
    if (rc == AHV_CAMERA_SENSOR_ARGUMENT) return AHV_CAMERA_BRIDGE_ARGUMENT;
    if (rc == AHV_CAMERA_SENSOR_UNSUPPORTED) return AHV_CAMERA_BRIDGE_UNSUPPORTED;
    if (rc) { failed = 1; (void)stop(AHV_CAMERA_BRIDGE_IO_ERROR); return AHV_CAMERA_BRIDGE_IO_ERROR; }
    return 0;
}
static int32_t sensor_read(void *object, uint32_t address, uint32_t bits, uint32_t *value)
{
    if (!value) return AHV_CAMERA_BRIDGE_ARGUMENT;
    SensorOperation op = {.address = address, .bits = bits};
    int32_t rc = run(sensor_control, object, &op, sizeof(op));
    if (!rc) *value = op.value;
    return rc;
}
static int32_t sensor_write(void *object, uint32_t address, uint32_t bits,
                            uint32_t value, uint32_t mask)
{
    SensorOperation op = {address, bits, value, mask, 1};
    return run(sensor_control, object, &op, sizeof(op));
}
#endif
static int32_t unsupported(void *client) { (void)client; return AHV_CAMERA_BRIDGE_UNSUPPORTED; }
static int32_t shutdown(void *owner, void *a, void *b, void *c, void *d)
{
    (void)owner; (void)a; (void)b; (void)c; (void)d;
    failed = 1;
    return stop(AHV_CAMERA_BRIDGE_ABORTED);
}
int32_t ahv_camera_iokit_shutdown(void)
{
#if AHV_CAMERA_KERNEL_JPEG_ENTRY
    int32_t jpeg_rc = CALL(AHV_CAMERA_KERNEL_JPEG_SHUTDOWN, int32_t (*)(void))();
#endif
    int32_t rc = gate && timer ? run(shutdown, 0, 0, 0) : 0;
#if AHV_CAMERA_KERNEL_JPEG_ENTRY
    if (!rc) rc = jpeg_rc;
#endif
    if (print) print("AppleHV camera shutdown: error=%d stopped=%u pending=%u\n", rc, !capturing, bridge.count);
    return rc;
}
static const struct { uintptr_t address, expected; void *replacement; } hooks[] = {
    {AHV_CAMERA_CAPTURE_HOOK, AHV_CAMERA_CAPTURE_ORIGINAL, ahv_camera_iokit_capture},
    {AHV_CAMERA_TRANSFER_HOOK, AHV_CAMERA_TRANSFER_ORIGINAL, ahv_camera_iokit_transfer},
    {AHV_CAMERA_ABORT_HOOK, AHV_CAMERA_ABORT_ORIGINAL, ahv_camera_iokit_abort},
    {AHV_CAMERA_UNSUPPORTED_HOOK, AHV_CAMERA_UNSUPPORTED_ORIGINAL, unsupported},
    {AHV_CAMERA_CLOSE_HOOK, AHV_CAMERA_CLOSE_ORIGINAL, ahv_camera_iokit_close},
#if AHV_CAMERA_STREAM_PROFILE == 1
    {AHV_CAMERA_SENSOR_READ_HOOK, AHV_CAMERA_SENSOR_READ_ORIGINAL, sensor_read},
    {AHV_CAMERA_SENSOR_WRITE_HOOK, AHV_CAMERA_SENSOR_WRITE_ORIGINAL, sensor_write},
#endif
};
void ahv_camera_iokit_configure(volatile uint32_t *rsb, AhvCameraPrint logger,
                               AhvCameraMapIO map_io, MapDevice map_device)
{
    void *loop = 0, *parent = 0, *held_root = 0;
    int gate_added = 0, timer_added = 0, provider_attached = 0, sensor_attached = 0;
    print = logger; original_map = map_device;
    ahv_camera_backend_configure(rsb, logger, map_io, map_ring);
    if (provider) return;
    for (unsigned i = 0; i < sizeof(hooks)/sizeof(hooks[0]); ++i)
        if (*(volatile uint32_t *)hooks[i].address != hooks[i].expected) {
            print("AppleHV camera install: rejected hook=%u\n", i); return;
        }
    if (find_service("IOCameraSensor") || find_service("AppleH1CamIn")) {
        print("AppleHV camera install: rejected existing service\n"); return;
    }
    int loaded = CALL(AHV_CAMERA_LOAD_KEXT, int (*)(const char *, int))("com.apple.driver.AppleH1CameraInterface", 0);
    int family = CALL(AHV_CAMERA_LOAD_KEXT, int (*)(const char *, int))("com.apple.iokit.IOCameraFamily", 0);
    void *root = find_service("IOCoreSurfaceRoot");
    print("AppleHV camera install: H1=%u family=%u root=%p\n", loaded, family, root);
    if (!loaded || !family || !root) return;
    provider = CALL(AHV_CAMERA_ALLOCATE_CLASS, void *(*)(const char *))("AppleH1CamIn");
    if (!provider || WORD(provider, 0) != AHV_CAMERA_PROVIDER_VTABLE ||
        !METHOD(provider, AHV_CAMERA_INIT_SLOT, int (*)(void *, void *))(provider, 0)) goto failed;
    for (unsigned i = 0x50; i < 0xd4; ++i) ((uint8_t *)provider)[i] = 0;
    retain_object(root); held_root = root; WORD(provider, 0x54) = (uintptr_t)root;
    loop = CALL(AHV_CAMERA_CREATE_LOOP, void *(*)(void))();
    if (!loop) goto failed;
    WORD(provider, 0x68) = (uintptr_t)loop;
    gate = CALL(AHV_CAMERA_CREATE_GATE, void *(*)(void *, void *))(provider, 0);
    if (!gate || METHOD(loop, AHV_CAMERA_ADD_EVENT_SLOT,
                       int32_t (*)(void *, void *))(loop, gate)) goto failed;
    gate_added = 1;
    WORD(provider, 0x58) = (uintptr_t)gate;
    WORD(provider, 0x70) = (uintptr_t)provider + 0x70;
    WORD(provider, 0x74) = WORD(provider, 0x70);
    parent = CALL(AHV_CAMERA_PLATFORM, void *(*)(void))();
    if (!parent || !METHOD(provider, 0x1d0, int (*)(void *, void *))(provider, parent)) goto failed;
    provider_attached = 1;
    timer = CALL(AHV_CAMERA_CREATE_TIMER, void *(*)(void *, void *))(provider, tick);
    if (!timer || METHOD(loop, AHV_CAMERA_ADD_EVENT_SLOT,
                        int32_t (*)(void *, void *))(loop, timer)) goto failed;
    timer_added = 1;
    AhvCameraBridgeIO io = {0, acquire, release, finish, complete};
    if (ahv_camera_bridge_init_stream(&bridge, &io, AHV_CAMERA_STREAM_PROFILE)) goto failed;
    sensor = CALL(AHV_CAMERA_ALLOCATE_CLASS, void *(*)(const char *))("IOCameraSensor");
#if AHV_CAMERA_STREAM_PROFILE == 1
    if (sensor && WORD(sensor, 0) != AHV_CAMERA_SENSOR_READ_HOOK - 0x358u) goto failed;
#endif
    int ready = sensor && METHOD(sensor, AHV_CAMERA_INIT_SLOT, int (*)(void *, void *))(sensor, 0);
    if (ready) ready = CALL(AHV_CAMERA_SET_PROPERTY,
        int (*)(void *, const char *, const char *))(sensor, "IOUserClientClass", "IOCameraSensorUserClient");
    if (ready) ready = METHOD(sensor, 0x1d0, int (*)(void *, void *))(sensor, provider);
    if (!ready) goto failed;
    sensor_attached = 1;
    for (unsigned i = 0; i < sizeof(hooks)/sizeof(hooks[0]); ++i)
        *(volatile uint32_t *)hooks[i].address = (uintptr_t)hooks[i].replacement;
    __asm__ volatile("dsb sy" ::: "memory");
    ready = METHOD(sensor, 0x174, int (*)(void *, void *))(sensor, provider);
    if (!ready) {
        for (unsigned i = 0; i < sizeof(hooks)/sizeof(hooks[0]); ++i)
            *(volatile uint32_t *)hooks[i].address = hooks[i].expected;
        __asm__ volatile("dsb sy" ::: "memory");
        goto failed;
    }
    METHOD(provider, 0x16c, void (*)(void *, uint32_t))(provider, 0);
    print("AppleHV camera install: published sensor=%p H1=%p gate=%p timer=%p queue=6\n",
          sensor, provider, gate, timer);
#if AHV_CAMERA_KERNEL_JPEG_ENTRY
    CALL(AHV_CAMERA_KERNEL_JPEG_ENTRY, void (*)(AhvCameraPrint))(logger);
#endif
    return;
failed:
    /* H1 inherits IOService::free; it does not release these added references.
     * Remove event sources and registry links before dropping their owners. */
    if (sensor_attached)
        METHOD(sensor, 0x1d4, void (*)(void *, void *))(sensor, provider);
    release_object(sensor); sensor = 0;
    if (timer_added) METHOD(loop, AHV_CAMERA_REMOVE_EVENT_SLOT,
        int32_t (*)(void *, void *))(loop, timer);
    if (gate_added) METHOD(loop, AHV_CAMERA_REMOVE_EVENT_SLOT,
        int32_t (*)(void *, void *))(loop, gate);
    if (provider_attached)
        METHOD(provider, 0x1d4, void (*)(void *, void *))(provider, parent);
    if (held_root) WORD(provider, 0x54) = 0;
    if (loop) WORD(provider, 0x68) = 0;
    if (gate_added) WORD(provider, 0x58) = 0;
    release_object(timer); timer = 0;
    release_object(gate); gate = 0;
    release_object(loop);
    release_object(held_root);
    release_object(provider); provider = 0;
    print("AppleHV camera install: failed before capture\n");
}
