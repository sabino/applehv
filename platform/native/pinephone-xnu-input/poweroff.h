/* SPDX-License-Identifier: MIT */
#ifndef AHV_POWEROFF_H
#define AHV_POWEROFF_H
#include <stdint.h>

/* Called only from the stock final halt path, after BSD sync/unmount.
 * Drain may sleep: it must run with IRQs available. PMIC callbacks return
 * true only on completed transfers and serialize shared RSB transactions.
 * Success means a real poweroff request was sent, not proof power went away.
 * The caller must report failure if execution continues after the grace time. */
typedef struct {
    void *context;
    int (*drain)(void *);
    int (*pmic_read)(void *, uint8_t, uint8_t *);
    int (*pmic_write)(void *, uint8_t, uint8_t);
    int (*backlight_off)(void *);
} AhvPoweroffIO;
typedef struct {
    uint32_t drained, backlight_off, requested;
    int drain_status;
    uint8_t off_before, off_request;
} AhvPoweroffResult;
enum { AHV_POWEROFF_ARGUMENT=-1, AHV_POWEROFF_DRAIN=-2,
       AHV_POWEROFF_PMIC=-3, AHV_POWEROFF_BACKLIGHT=-4,
       AHV_POWEROFF_ALREADY_REQUESTED=-5 };
int ahv_poweroff_request(const AhvPoweroffIO *, AhvPoweroffResult *);
#endif
