/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_ENCODE_H
#define AHV_CAMERA_ENCODE_H
#include <stddef.h>
#include <stdint.h>

/* CPU conversion followed by the guest's own ImageIO JPEG encoder. The caller
 * selects and verifies all API bindings against its exact shared-cache image.
 * The returned CFData has one owned reference; the provider owns BGRA storage. */
typedef struct {
    int32_t (*lock)(void *, uint32_t, void *);
    int32_t (*unlock)(void *, uint32_t, void *);
    uint32_t (*width)(void *), (*height)(void *), (*stride)(void *),
             (*bytes)(void *), (*format)(void *);
    void *(*address)(void *);
    void *(*allocate)(size_t);
    void (*free)(void *);
    void *(*rgb)(void);
    void (*rgb_release)(void *);
    void *(*provider)(void *, const void *, size_t,
                      void (*)(void *, const void *, size_t));
    void (*provider_release)(void *);
    void *(*image)(size_t, size_t, size_t, size_t, size_t, void *, uint32_t,
                   void *, const float *, int, int);
    void (*image_release)(void *);
    void *(*data)(void *, int32_t);
    int32_t (*data_length)(void *);
    const uint8_t *(*data_address)(void *);
    void *(*string)(void *, const char *, uint32_t);
    void (*release)(void *);
    void *(*destination)(void *, void *, size_t, void *);
    void (*add_image)(void *, void *, void *);
    int (*finalize)(void *);
} AhvCameraEncodeAPI;

int ahv_camera_encode_jpeg(const AhvCameraEncodeAPI *, void *surface, void **data);
#endif
