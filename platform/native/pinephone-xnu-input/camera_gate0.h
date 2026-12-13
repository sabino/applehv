/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_GATE0_H
#define AHV_CAMERA_GATE0_H
#include <stdint.h>

/* Original, one-shot PinePhone OV5640 identity probe. No sensor-register
 * value writes, capture-engine access, DMA, or frame streaming. Call only
 * from the thread-call poller, with exclusive camera-bus ownership.
 * MMIO offsets below are relative to the mapped CCU page (PIO at +0x800).
 * PMIC callbacks must return true only for completed RSB transfers.
 * counter is the measured 24 MHz physical counter; delay must be bounded. */
typedef struct {
    void *context;
    uint32_t (*read)(void *, uint32_t);
    void (*write)(void *, uint32_t, uint32_t);
    int (*pmic_read)(void *, uint8_t, uint8_t *);
    int (*pmic_write)(void *, uint8_t, uint8_t);
    uint64_t (*counter)(void *);
    int (*delay)(void *, uint32_t ticks);
} AhvCameraIO;

enum { AHV_CAMERA_OK = 0, AHV_CAMERA_ARGUMENT = -1,
       AHV_CAMERA_POWER = -2, AHV_CAMERA_BUS = -3,
       AHV_CAMERA_NACK = -4, AHV_CAMERA_TIMEOUT = -5,
       AHV_CAMERA_ID = -6, AHV_CAMERA_RESTORE = -7 };
enum { AHV_CAMERA_POWER_REJECT_NONE = 0, AHV_CAMERA_POWER_REJECT_READ = 1,
       AHV_CAMERA_POWER_REJECT_ENABLED = 2, AHV_CAMERA_POWER_REJECT_VOLTAGE = 3 };
enum { AHV_CAMERA_REQUIRE_OFF = 1, AHV_CAMERA_ADOPT_ANALOG = 2 };
typedef struct {
    int error, restore_error;
    uint32_t stage, restored;
    uint8_t address, id_high, id_low;
    uint8_t pmic_before[5], pmic_after[5];
    uint8_t restore_pmic_mask;
    uint16_t restore_mmio_mask;
    uint8_t pmic_read_mask, power_rejection;
} AhvCameraResult;
typedef struct {
    AhvCameraIO io;
    AhvCameraResult result;
    uint32_t saved[9], active;
} AhvCameraPower;
/* Zero-initialize before first use. Begin keeps an identified sensor powered;
 * end is idempotent and restores only the owned register masks. A failed begin
 * attempts rollback itself. Failed restoration retains ownership for retry;
 * a later successful end clears that failure. Stop/idle CSI before end.
 * ADOPT_ANALOG permits inherited DLDO3 only at verified 2.8 V; ELDO3 must
 * remain off. Enabled shared ALDO1 must already be at verified 1.8 V. */
int ahv_camera_power_begin(AhvCameraPower *, const AhvCameraIO *, int require_off);
int ahv_camera_power_end(AhvCameraPower *);
/* Shutdown cleanup reports restoration failures separately from a rejected
 * begin/operation. An untouched preflight owns no hardware to restore; retain
 * its original result.error for the caller's Camera failure report. */
int ahv_camera_power_cleanup(AhvCameraPower *);
int ahv_camera_gate0(const AhvCameraIO *, AhvCameraResult *);
/* Operation after identity, before power restoration. Capture requires the
 * sensor's AVDD/DVDD off initially, so no live configuration is discarded. */
int ahv_camera_powered_run(const AhvCameraIO *, AhvCameraResult *, int require_off,
                          int (*operation)(const AhvCameraIO *, void *), void *);
int ahv_camera_read_register(const AhvCameraIO *, uint16_t, uint8_t *);
int ahv_camera_write_register(const AhvCameraIO *, uint16_t, uint8_t);
#endif
