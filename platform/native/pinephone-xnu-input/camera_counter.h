/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_COUNTER_H
#define AHV_CAMERA_COUNTER_H
#include <stdint.h>
typedef struct {
    uint64_t last;
    uint32_t rejected, exhausted;
} AhvCameraCounter;
/* Original bounded reader for the A64 rollover instability described by
 * Linux's SUN50I_ERRATUM_UNKNOWN1. Freeze on exhaustion: caller deadlines
 * retain their independent iteration bound. */
uint64_t ahv_camera_stable_counter(uint64_t (*read)(void *), void *, AhvCameraCounter *);
#endif
