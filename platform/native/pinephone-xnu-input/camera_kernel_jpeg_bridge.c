/* SPDX-License-Identifier: MIT */
#include "camera_kernel_jpeg_bridge.h"

static int disjoint(const AhvKernelJpegSurface *a, const AhvKernelJpegSurface *b)
{
    if (!a->data.pixels || !b->data.pixels || !a->data.bytes || !b->data.bytes ||
        (uintptr_t)a->data.pixels > UINTPTR_MAX - a->data.bytes ||
        (uintptr_t)b->data.pixels > UINTPTR_MAX - b->data.bytes ||
        a->surface == b->surface || a->descriptor == b->descriptor) return 0;
    return (uintptr_t)a->data.pixels + a->data.bytes <= (uintptr_t)b->data.pixels ||
           (uintptr_t)b->data.pixels + b->data.bytes <= (uintptr_t)a->data.pixels;
}
int32_t ahv_camera_kernel_jpeg_request(const AhvKernelJpegIO *io,
    const void *input, size_t input_bytes, void *output, size_t output_bytes)
{
    if (!io || !io->acquire || !io->finish || !io->release || !input || !output ||
        input_bytes != 40 || output_bytes != 40) return AHV_CAMERA_BRIDGE_ARGUMENT;
    uint32_t request[10];
    for (unsigned n = 0; n < 40; ++n) ((uint8_t *)request)[n] = ((const uint8_t *)input)[n];
    request[6] = 0;
    for (unsigned n = 0; n < 40; ++n) ((uint8_t *)output)[n] = ((const uint8_t *)request)[n];
    if (request[0] || request[3] || !request[1] || !request[4] ||
        request[1] == request[4] || !request[2] || !request[5] ||
        !request[7] || !request[8]) return AHV_CAMERA_BRIDGE_ARGUMENT;
    AhvKernelJpegSurface source, dest;
    /* Explicit volatile stores keep the freestanding ARM link independent
     * of compiler-generated __aeabi_memclr helpers. */
    for (size_t n = 0; n < sizeof(source); ++n) {
        ((volatile uint8_t *)&source)[n] = 0;
        ((volatile uint8_t *)&dest)[n] = 0;
    }
    int32_t rc = io->acquire(io->context, request[1], 0, &source);
    if (rc) return rc;
    if ((source.format != AHV_JPEG_YUVS && source.format != AHV_JPEG_YUVF) ||
        source.data.width != request[7] || source.data.height != request[8] ||
        source.data.bytes != request[2]) { rc = AHV_CAMERA_BRIDGE_ARGUMENT; goto source_done; }
    rc = io->acquire(io->context, request[4], 1, &dest);
    if (rc) goto source_done;
    size_t used = 0;
    if (dest.format != 0x4a504547 || dest.data.bytes != request[5] ||
        dest.data.bytes > 0x200000 || !disjoint(&source, &dest)) rc = AHV_CAMERA_BRIDGE_ARGUMENT;
    else {
        int encoded = ahv_camera_kernel_jpeg_encode(&source.data, source.format,
                                                    dest.data.pixels, dest.data.bytes, &used);
        rc = encoded == AHV_JPEG_ARGUMENT ? AHV_CAMERA_BRIDGE_ARGUMENT :
             encoded ? AHV_CAMERA_BRIDGE_IO_ERROR : 0;
    }
    {
        int32_t finished = io->finish(io->context, &dest, !rc);
        if (!rc) rc = finished;
    }
    io->release(io->context, &dest);
    {
        int32_t finished = io->finish(io->context, &source, 0);
        if (!rc) rc = finished;
    }
    io->release(io->context, &source);
    if (!rc) {
        request[6] = (uint32_t)used;
        for (unsigned n = 0; n < 40; ++n) ((uint8_t *)output)[n] = ((const uint8_t *)request)[n];
    }
    return rc;
source_done:
    (void)io->finish(io->context, &source, 0);
    io->release(io->context, &source);
    return rc;
}
