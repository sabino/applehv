/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_PREVIEW_NATIVE_H
#define AHV_CAMERA_PREVIEW_NATIVE_H
#include <stdint.h>
#include <stddef.h>
typedef struct {
    uintptr_t (*map_io)(uintptr_t, uint32_t);
    uintptr_t (*map_device)(uintptr_t, uintptr_t, uintptr_t, uint32_t);
    void (*print)(const char *, ...);
    uint64_t (*counter)(void *);
} AhvPreviewBindings;
void ahv_preview_native_configure(const AhvPreviewBindings *);
/* Called only with idle CSI and CPU ownership of a complete VGA UYVY frame. */
int ahv_preview_native_present(const volatile uint8_t *, size_t);
int ahv_preview_native_end(void);
#endif
