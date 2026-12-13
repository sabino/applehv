/* SPDX-License-Identifier: MIT */
#include "camera_encode.h"
#include "camera_encode_api.h"

#define API(field, symbol) .field = (__typeof__(((AhvCameraEncodeAPI *)0)->field)) \
    (uintptr_t)AHV_ENCODING_##symbol
static const AhvCameraEncodeAPI api = {
    API(lock, IOSurfaceLock), API(unlock, IOSurfaceUnlock),
    API(width, IOSurfaceGetWidth), API(height, IOSurfaceGetHeight),
    API(stride, IOSurfaceGetBytesPerRow), API(bytes, IOSurfaceGetAllocSize),
    API(format, IOSurfaceGetPixelFormat), API(address, IOSurfaceGetBaseAddress),
    API(allocate, malloc), API(free, free),
    API(rgb, CGColorSpaceCreateDeviceRGB), API(rgb_release, CGColorSpaceRelease),
    API(provider, CGDataProviderCreateWithData), API(provider_release, CGDataProviderRelease),
    API(image, CGImageCreate), API(image_release, CGImageRelease),
    API(data, CFDataCreateMutable), API(data_length, CFDataGetLength),
    API(data_address, CFDataGetBytePtr), API(string, CFStringCreateWithCString),
    API(release, CFRelease), API(destination, CGImageDestinationCreateWithData),
    API(add_image, CGImageDestinationAddImage), API(finalize, CGImageDestinationFinalize),
};

__attribute__((section(".text.entry")))
int ahv_camera_encode_entry(void *surface, void **data)
{
    return ahv_camera_encode_jpeg(&api, surface, data);
}
