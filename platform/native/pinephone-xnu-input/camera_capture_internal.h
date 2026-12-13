/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_CAPTURE_INTERNAL_H
#define AHV_CAMERA_CAPTURE_INTERNAL_H
#include "camera_capture.h"
/* Shared register operations for the bounded diagnostic and persistent
 * receiver. Callers validate the full plan before allowing hardware writes. */
int ahv_capture_setting(const AhvCaptureIO *, const AhvSensorSetting *,
                         AhvCaptureResult *);
int ahv_capture_sensor_matches(const AhvCaptureIO *, const AhvCapturePlan *,
                                AhvCaptureResult *);
int ahv_capture_exposure(const AhvCaptureIO *, AhvStreamSample *);
#endif
