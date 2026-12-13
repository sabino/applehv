/* SPDX-License-Identifier: MIT */
#include "camera_bridge.h"

_Static_assert(sizeof(AhvCameraRequest) == AHV_CAMERA_REQUEST_BYTES,
               "legacy capture request size");
_Static_assert(sizeof(AhvCameraTransferRequest) == 48, "legacy transfer request size");

int ahv_camera_bridge_init(AhvCameraBridge *b, const AhvCameraBridgeIO *io)
{
    return ahv_camera_bridge_init_stream(b, io, AHV_CAMERA_STREAM_LEGACY);
}
int ahv_camera_bridge_init_stream(AhvCameraBridge *b, const AhvCameraBridgeIO *io,
                                  AhvCameraStream stream)
{
    if (!b || !io || !io->acquire || !io->release ||
        !io->finish || !io->complete ||
        (stream != AHV_CAMERA_STREAM_LEGACY && stream != AHV_CAMERA_STREAM_H1ISP)) return -1;
    AhvCameraBridgeIO saved = *io;
    /* The ARM freestanding link has no compiler memmove runtime. Preserve
     * an aliased IO table before clearing the bridge with explicit stores. */
    for (size_t i = 0; i < sizeof(*b); ++i) ((volatile uint8_t *)b)[i] = 0;
    b->io = saved;
    b->stream = stream;
    return 0;
}
static int32_t request_valid(const AhvCameraRequest *r, AhvCameraStream stream)
{
    if (!r->callback || r->callback_hi || r->refcon_hi ||
        r->argument_hi || !r->surface_id) return AHV_CAMERA_BRIDGE_ARGUMENT;
    uint32_t flags = r->mode || stream == AHV_CAMERA_STREAM_H1ISP ? 0u : 8u;
    if (r->mode > 1 || r->flags != flags)
        return AHV_CAMERA_BRIDGE_UNSUPPORTED;
    uint32_t width = r->mode ? 640u : 400u, height = r->mode ? 480u : 304u;
    if (r->mode && stream == AHV_CAMERA_STREAM_H1ISP &&
        r->sensor_width == 1600 && r->sensor_height == 1200) {
        width = 1600; height = 1200;
    }
    if (r->sensor_width != width || r->sensor_height != height ||
        r->crop_x || r->crop_y || r->crop_width != width ||
        r->crop_height != height) return AHV_CAMERA_BRIDGE_ARGUMENT;
    return 0;
}
static int owned(const AhvCameraDestination *d)
{
    const AhvBgraSurface *s = &d->bgra;
    return d->port && d->surface && d->descriptor && d->mapping &&
           s->pixels && s->bytes &&
           (uintptr_t)s->pixels <= UINTPTR_MAX - s->bytes;
}
static int destination_valid(const AhvCameraDestination *d, uint32_t mode,
                              AhvCameraStream stream)
{
    if (!owned(d)) return 0;
    if (mode) {
        const AhvYuyvSurface *s = &d->yuyv;
        if (stream == AHV_CAMERA_STREAM_H1ISP && d->format == 0x79757673u &&
            s->width == 1600 && s->height == 1200)
            return s->stride >= 3200 && s->stride < 3264 &&
                   s->bytes >= (uint64_t)s->stride * 1200;
        if (stream == AHV_CAMERA_STREAM_H1ISP && d->format == 0x42475241u)
            return s->width == 640 && s->height == 480 && s->stride == 2560 && s->bytes >= 1228800;
        return d->format == 0x79757673u && s->width == 640 && s->height == 480 &&
               s->stride == 1280 && s->bytes >= 614400;
    }
    const AhvBgraSurface *s = &d->bgra;
    if (stream == AHV_CAMERA_STREAM_H1ISP) {
        uint32_t bpp = d->format == 0x79757673u ? 2u : 4u;
        return (d->format == 0x79757673u || d->format == 0x42475241u) &&
               s->width == 400 && s->height == 304 && s->stride >= 400 * bpp &&
               s->stride < 400 * bpp + 64 && s->bytes >= (uint64_t)s->stride * 304;
    }
    return d->format == 0x42475241u && s->width == 304 && s->height == 400 &&
           s->stride == 1216 && s->bytes >= 486400;
}
static int overlaps(const AhvCameraDestination *a, const AhvCameraDestination *b)
{
    if (a->surface == b->surface || a->descriptor == b->descriptor) return 1;
    uintptr_t ap = (uintptr_t)a->bgra.pixels, bp = (uintptr_t)b->bgra.pixels;
    return ap < bp + b->bgra.bytes && bp < ap + a->bgra.bytes;
}
int32_t ahv_camera_bridge_submit(AhvCameraBridge *b, uintptr_t client,
                                 const void *request, size_t bytes)
{
    if (!b || !b->io.acquire || !client || !request ||
        bytes != sizeof(AhvCameraRequest)) return AHV_CAMERA_BRIDGE_ARGUMENT;
    AhvCameraPending p = {.client = client};
    /* No alignment requirement on a serialized message. */
    for (size_t i = 0; i < bytes; ++i)
        ((uint8_t *)&p.request)[i] = ((const uint8_t *)request)[i];
    int32_t rc = request_valid(&p.request, b->stream);
    if (rc) return rc;
    if (b->count == AHV_CAMERA_QUEUE_CAPACITY) return AHV_CAMERA_BRIDGE_BUSY;
    for (uint32_t i = 0; i < b->count; ++i)
        if (b->pending[i].request.surface_id == p.request.surface_id)
            return AHV_CAMERA_BRIDGE_BUSY;
    rc = b->io.acquire(b->io.context, client, p.request.surface_id, &p.destination);
    if (rc) return rc;
    if (!destination_valid(&p.destination, p.request.mode, b->stream)) rc = AHV_CAMERA_BRIDGE_ARGUMENT;
    if (!rc && b->stream == AHV_CAMERA_STREAM_H1ISP &&
        (p.destination.bgra.width != p.request.sensor_width ||
         p.destination.bgra.height != p.request.sensor_height)) rc = AHV_CAMERA_BRIDGE_ARGUMENT;
    for (uint32_t i = 0; !rc && i < b->count; ++i)
        if (overlaps(&p.destination, &b->pending[i].destination))
            rc = AHV_CAMERA_BRIDGE_BUSY;
    if (rc) {
        b->io.release(b->io.context, client, &p.destination);
        return rc;
    }
    b->pending[b->count++] = p;
    ++b->submitted;
    return 0;
}
static AhvCameraPending remove_pending(AhvCameraBridge *b, uint32_t index)
{
    AhvCameraPending p = b->pending[index];
    --b->count;
    for (uint32_t i = index; i < b->count; ++i)
        b->pending[i] = b->pending[i + 1];
    b->pending[b->count] = (AhvCameraPending){0};
    return p;
}
static int32_t complete(AhvCameraBridge *b, AhvCameraPending *p, int32_t rc)
{
    int32_t finish_rc = b->io.finish(b->io.context, &p->destination, !rc);
    if (!rc) rc = finish_rc;
    if (b->io.complete(b->io.context, p->client, &p->request,
                       p->destination.port, rc)) ++b->notify_failed;
    b->io.release(b->io.context, p->client, &p->destination);
    return rc;
}
int32_t ahv_camera_bridge_deliver(AhvCameraBridge *b,
                                  const volatile uint8_t *uyvy, size_t bytes,
                                  uint32_t width, uint32_t height,
                                  uint32_t stride, unsigned turns)
{
    if (!b || !b->io.acquire) return AHV_CAMERA_BRIDGE_ARGUMENT;
    if (!b->count) return AHV_CAMERA_BRIDGE_BUSY;
    AhvCameraPending p = remove_pending(b, 0);
    /* Stock Camera adds a clockwise quarter-turn EXIF orientation for its
     * portrait pose. Compose the raw still with that existing transform so
     * it agrees with the accepted preview orientation. */
    int converted;
    if (b->stream == AHV_CAMERA_STREAM_H1ISP) {
        converted = p.destination.format == 0x79757673u ?
            ahv_uyvy_to_yuyv_video_scaled(uyvy, bytes, width, height, stride, &p.destination.yuyv, turns) :
            ahv_uyvy_to_bgra_scaled(uyvy, bytes, width, height, stride, &p.destination.bgra, turns);
    } else converted = p.request.mode ?
        ahv_uyvy_to_yuyv(uyvy, bytes, width, height, stride, &p.destination.yuyv,
                         turns == 3 ? 2 : (turns == 1 ? 0 : 1)) :
        ahv_uyvy_to_bgra_rotated(uyvy, bytes, width, height, stride, &p.destination.bgra, turns);
    int32_t rc = converted ? AHV_CAMERA_BRIDGE_ARGUMENT : 0;
    rc = complete(b, &p, rc);
    if (!rc) ++b->delivered;
    else ++b->failed;
    return rc;
}
int32_t ahv_camera_bridge_transfer(AhvCameraBridge *b, uintptr_t client,
                                    const void *request, size_t bytes)
{
    if (!b || !b->io.acquire || !client || !request ||
        bytes != sizeof(AhvCameraTransferRequest)) return AHV_CAMERA_BRIDGE_ARGUMENT;
    AhvCameraTransferRequest r;
    for (size_t i = 0; i < bytes; ++i) ((uint8_t *)&r)[i] = ((const uint8_t *)request)[i];
    /* 7E18's synchronous IOSurface transfer initializes LayerID only when
     * the compositor flag is set. With flags == 0 that word is unused stack
     * data, not an instruction to composite. Keep real compositor requests
     * unsupported, and preserve the legacy contract. */
    if (r.callback || r.callback_hi || r.refcon || r.refcon_hi || r.argument ||
        r.argument_hi || r.framebuffer || r.swap || r.flags ||
        (b->stream == AHV_CAMERA_STREAM_LEGACY && r.layer))
        return AHV_CAMERA_BRIDGE_UNSUPPORTED;
    if (!r.source_id || !r.destination_id || r.source_id == r.destination_id)
        return AHV_CAMERA_BRIDGE_ARGUMENT;
    /* Do not map a surface still owned by a capture request, even if its ID
     * belongs to another client. Independent aliases are checked after map. */
    for (uint32_t i = 0; i < b->count; ++i)
        if (b->pending[i].request.surface_id == r.source_id ||
            b->pending[i].request.surface_id == r.destination_id)
            return AHV_CAMERA_BRIDGE_BUSY;
    AhvCameraDestination source = {0}, destination = {0};
    int32_t rc = b->io.acquire(b->io.context, client, r.source_id, &source);
    if (rc) return rc;
    if (!destination_valid(&source, 1, b->stream)) { rc = AHV_CAMERA_BRIDGE_ARGUMENT; goto release_source; }
    rc = b->io.acquire(b->io.context, client, r.destination_id, &destination);
    if (rc) goto release_source;
    uint32_t width = b->stream == AHV_CAMERA_STREAM_H1ISP ? 512 : 400;
    uint32_t height = b->stream == AHV_CAMERA_STREAM_H1ISP ? 384 : 300;
    if (!owned(&destination) || destination.format != 0x42475241u ||
        destination.bgra.width != width || destination.bgra.height != height ||
        destination.bgra.stride != width * 4 || destination.bgra.bytes < width * height * 4)
        rc = AHV_CAMERA_BRIDGE_ARGUMENT;
    if (!rc && overlaps(&source, &destination)) rc = AHV_CAMERA_BRIDGE_BUSY;
    for (uint32_t i = 0; !rc && i < b->count; ++i)
        if (overlaps(&source, &b->pending[i].destination) ||
            overlaps(&destination, &b->pending[i].destination)) rc = AHV_CAMERA_BRIDGE_BUSY;
    if (!rc && (source.format == 0x42475241u ?
            ahv_bgra_to_bgra_scaled(&source.bgra, &destination.bgra) :
            (b->stream == AHV_CAMERA_STREAM_H1ISP ?
             ahv_yuyv_video_to_bgra_scaled(&source.yuyv, &destination.bgra) :
             ahv_yuyv_to_bgra_scaled(&source.yuyv, &destination.bgra))))
        rc = AHV_CAMERA_BRIDGE_ARGUMENT;
    int32_t finished = b->io.finish(b->io.context, &destination, !rc);
    if (!rc) rc = finished;
    b->io.release(b->io.context, client, &destination);
release_source:
    {
        int32_t finished = b->io.finish(b->io.context, &source, 0);
        if (!rc) rc = finished;
    }
    b->io.release(b->io.context, client, &source);
    return rc;
}
void ahv_camera_bridge_cancel(AhvCameraBridge *b, uintptr_t client, int32_t rc)
{
    if (!b || !b->io.acquire) return;
    if (!rc) rc = AHV_CAMERA_BRIDGE_ABORTED;
    for (uint32_t i = 0, remaining = b->count; remaining && i < b->count;
         --remaining) {
        if (client && b->pending[i].client != client) { ++i; continue; }
        AhvCameraPending p = remove_pending(b, i);
        ++b->cancelled;
        complete(b, &p, rc);
    }
}
