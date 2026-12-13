/* SPDX-License-Identifier: MIT */
#include "camera_encode.h"
#include "camera_still.h"

static void release_pixels(void *info, const void *pixels, size_t bytes)
{
    (void)bytes;
    const AhvCameraEncodeAPI *api = info;
    api->free((void *)pixels);
}
int ahv_camera_encode_jpeg(const AhvCameraEncodeAPI *api, void *surface, void **out)
{
    if (!out) return 0;
    *out = 0;
    if (!api || !surface || !api->lock || !api->unlock || !api->width ||
        !api->height || !api->stride || !api->bytes || !api->format ||
        !api->address || !api->allocate || !api->free || !api->rgb ||
        !api->rgb_release || !api->provider || !api->provider_release ||
        !api->image || !api->image_release || !api->data || !api->data_length ||
        !api->data_address || !api->string || !api->release ||
        !api->destination || !api->add_image || !api->finalize) return 0;
    uint32_t width = api->width(surface), height = api->height(surface);
    uint32_t stride = api->stride(surface), bytes = api->bytes(surface);
    if (width != 640 || height != 480 || stride != 1280 ||
        bytes < 614400 || bytes > 0x100000 || api->format(surface) != 0x79757673)
        return 0;
    if (api->lock(surface, 1, 0)) return 0;
    uint8_t *pixels = api->allocate(640u * 480u * 4u);
    int converted = 0;
    if (pixels) {
        AhvYuyvSurface source = {api->address(surface), bytes, width, height, stride};
        AhvBgraSurface target = {pixels, 640u * 480u * 4u, width, height, width * 4u};
        converted = !ahv_yuyv_to_bgra_scaled(&source, &target);
    }
    /* ImageIO may take a while. Only the conversion holds the source lock. */
    int unlocked = !api->unlock(surface, 1, 0);
    if (!converted || !unlocked) {
        if (pixels) api->free(pixels);
        return 0;
    }
    void *rgb = api->rgb();
    if (!rgb) { api->free(pixels); return 0; }
    void *provider = api->provider((void *)api, pixels, 640u * 480u * 4u, release_pixels);
    if (!provider) {
        api->rgb_release(rgb); api->free(pixels); return 0;
    }
    /* Little-endian BGRA, opaque skip-first alpha, identical to the stock
     * Camera thumbnail's CGImage convention. No interpolated resampling. */
    void *image = api->image(width, height, 8, 32, width * 4u, rgb,
                             0x2006, provider, 0, 0, 0);
    api->rgb_release(rgb);
    if (!image) { api->provider_release(provider); return 0; }
    void *data = api->data(0, 0);
    void *type = api->string(0, "public.jpeg", 0x08000100);
    void *destination = data && type ? api->destination(data, type, 1, 0) : 0;
    int success = 0;
    if (destination) {
        api->add_image(destination, image, 0);
        if (api->finalize(destination)) {
            int32_t length = api->data_length(data);
            const uint8_t *encoded = api->data_address(data);
            success = length >= 4 && length <= 4 * 1024 * 1024 && encoded &&
                encoded[0] == 0xff && encoded[1] == 0xd8 &&
                encoded[length - 2] == 0xff && encoded[length - 1] == 0xd9;
        }
        api->release(destination);
    }
    if (type) api->release(type);
    api->image_release(image);
    api->provider_release(provider);
    if (success) *out = data;
    else if (data) api->release(data);
    return success;
}
