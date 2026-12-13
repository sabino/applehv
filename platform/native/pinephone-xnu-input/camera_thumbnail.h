/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_THUMBNAIL_H
#define AHV_CAMERA_THUMBNAIL_H
#include <stdint.h>
#include <stddef.h>
int ahv_camera_thumbnail(const volatile uint8_t *frame,size_t bytes,
                           void (*print)(const char *,...));
#endif
