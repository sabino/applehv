/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_BACKEND_H
#define AHV_CAMERA_BACKEND_H
#include "camera_session.h"

typedef uintptr_t (*AhvCameraMapIO)(uintptr_t, uint32_t);
typedef uintptr_t (*AhvCameraMapDevice)(uintptr_t, uintptr_t, uintptr_t, uint32_t);
typedef void (*AhvCameraPrint)(const char *, ...);
/* Configure once, then serialize every operation on the camera work loop.
 * Configuration stores bindings only; hardware powers on at begin. This
 * backend maps only the reviewed CCU, CSI and exclusive four-frame region.
 * MapDevice must establish Device attributes for MMIO. For the exclusive
 * 0x59000000..0x59300000 ring it may instead validate an existing normal
 * mapping before first access; no conflicting alias may exist. Returning
 * anything except virtual_base + bytes rejects the mapping. The caller
 * must end capture before shutdown, and release each CPU view. */
void ahv_camera_backend_configure(volatile uint32_t *, AhvCameraPrint,
                                  AhvCameraMapIO, AhvCameraMapDevice);
int ahv_camera_backend_begin(void);
int ahv_camera_backend_poll(AhvCapturedFrame *);
int ahv_camera_backend_release(uint32_t index);
int ahv_camera_backend_sample(const AhvCapturedFrame *, AhvStreamSample *);
int ahv_camera_backend_end(void);
/* Only the three reviewed automatic-control registers are accessible here.
 * The caller owns the work-loop gate and has already begun capture. */
int ahv_camera_backend_sensor_read(uint16_t, uint8_t *);
int ahv_camera_backend_sensor_write(uint16_t, uint8_t);
uint64_t ahv_camera_backend_ticks(void);
const AhvCameraSession *ahv_camera_backend_state(void);
#endif
