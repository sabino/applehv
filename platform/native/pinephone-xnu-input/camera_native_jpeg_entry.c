/* SPDX-License-Identifier: MIT */
#include "camera_native_jpeg.h"
#include "camera_encode_api.h"
#define API(field, symbol) .field = (__typeof__(((AhvCameraNativeJPEGAPI *)0)->field)) \
    (uintptr_t)AHV_ENCODING_##symbol
static const AhvCameraNativeJPEGAPI api = {
    API(encode, softwareJPEGEncode), API(lock, IOSurfaceLock),
    API(unlock, IOSurfaceUnlock), API(bytes, IOSurfaceGetAllocSize),
    API(format, IOSurfaceGetPixelFormat), API(address, IOSurfaceGetBaseAddress),
    API(release, CFRelease)
};
__attribute__((section(".text.entry")))
int32_t ahv_camera_encode_entry(void *sample, void *scratch, void **surface, uint32_t *length)
{
    return ahv_camera_native_jpeg(&api, sample, scratch, surface, length);
}
