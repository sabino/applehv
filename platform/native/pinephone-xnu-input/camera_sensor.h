/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_SENSOR_H
#define AHV_CAMERA_SENSOR_H
#include <stdint.h>

typedef struct {
    void *context;
    int (*read)(void *, uint16_t reg, uint8_t *value);
    int (*write)(void *, uint16_t reg, uint8_t value);
} AhvCameraSensorIO;
enum {
    AHV_CAMERA_SENSOR_OK = 0,
    AHV_CAMERA_SENSOR_ARGUMENT = -1,
    AHV_CAMERA_SENSOR_UNSUPPORTED = -2,
    AHV_CAMERA_SENSOR_IO_ERROR = -3,
    AHV_CAMERA_SENSOR_UNSAFE = -4
};
/* Exact 7E18 H1ISP logical variables translated to OV5640 SCCB controls.
 * Only eight-bit variables with mask 0xff are supported. Exposure/AGC and
 * AWB preserve unrelated register bits. H1's frame-extension policy maps to
 * the OV5640 AEC night-mode bit, without changing PLL or DMA geometry.
 * Every write is read back; a failed transaction restores and verifies all
 * affected registers. UNSAFE means restoration could not be proven. */
int ahv_camera_sensor_read_variable(const AhvCameraSensorIO *, uint32_t address,
                                     uint32_t bits, uint32_t *value);
int ahv_camera_sensor_write_variable(const AhvCameraSensorIO *, uint32_t address,
                                      uint32_t bits, uint32_t value, uint32_t mask);
#endif
