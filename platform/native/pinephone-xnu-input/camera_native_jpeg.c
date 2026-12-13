/* SPDX-License-Identifier: MIT */
#include "camera_native_jpeg.h"
#define BAD_ARGUMENT ((int32_t)0xffffce14u)
#define BAD_OUTPUT ((int32_t)0xffffce0eu)
int32_t ahv_camera_native_jpeg(const AhvCameraNativeJPEGAPI *api, void *sample,
                               void *scratch, void **surface, uint32_t *length)
{
    (void)scratch;
    if (!surface || !length) return BAD_ARGUMENT;
    *surface = 0; *length = 0;
    if (!sample || !api || !api->encode || !api->lock || !api->unlock ||
        !api->bytes || !api->format || !api->address || !api->release) return BAD_ARGUMENT;
    void *result = 0;
    uint32_t size = 0;
    int locked = 0;
    int32_t rc = api->encode(sample, &result, &size);
    if (rc) goto finish;
    if (!result || size < 4) { rc = BAD_OUTPUT; goto finish; }
    rc = api->lock(result, 1, 0);
    if (rc) goto finish;
    locked = 1;
    uint32_t capacity = api->bytes(result);
    const uint8_t *data = api->address(result);
    if (!data || size > capacity || capacity > 0x400000u ||
        (uintptr_t)data > UINTPTR_MAX - capacity || api->format(result) != 0x4a504547u ||
        data[0] != 0xff || data[1] != 0xd8 ||
        data[size - 2] != 0xff || data[size - 1] != 0xd9) rc = BAD_OUTPUT;
finish:
    if (locked) {
        int32_t unlock = api->unlock(result, 1, 0);
        if (!rc) rc = unlock;
    }
    if (rc) { if (result) api->release(result); return rc; }
    *surface = result; *length = size;
    return 0;
}
