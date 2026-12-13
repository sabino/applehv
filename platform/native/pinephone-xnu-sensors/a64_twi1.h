/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A64_TWI1_H
#define APPLEHV_A64_TWI1_H
#include "sensor_bus.h"

enum { AHV_TWI1_CCU, AHV_TWI1_PIO, AHV_TWI1_CONTROLLER };
enum { AHV_TWI1_TIMEOUT = -20, AHV_TWI1_STATUS = -21,
       AHV_TWI1_BUSY = -22, AHV_TWI1_CLOCK = -23 };

/* MMIO errors may mean the write took effect. enter/leave serialize the whole
 * bounded operation, including shared PIO/CCU RMWs (CPU0 IRQ mask natively).
 * No PMIC callback exists: existing DLDO1 supplies must already be on. */
typedef struct {
    void *context;
    int (*read)(void *, unsigned region, uint32_t offset, uint32_t *);
    int (*write)(void *, unsigned region, uint32_t offset, uint32_t);
    uint64_t (*counter)(void *);
    uint32_t (*enter)(void *);
    void (*leave)(void *, uint32_t token);
    uint32_t timeout_ticks; /* whole transaction, including STOP */
} AhvTwi1IO;

typedef struct {
    AhvTwi1IO io;
    uint32_t saved[5], expected[5], restore_mask;
    uint32_t stage, status, control, last_error;
    uint8_t active, busy, faulted, stop_pending;
    int cleanup_error;
} AhvTwi1;

/* PH2/PH3 only, gate/reset bit1 only, APB2 read-only. Requires the existing
 * APB2 oscillator source at 24 MHz and an idle controller with INT_EN off.
 * Any failed restore retains ownership and prevents a new session. */
int ahv_twi1_start(AhvTwi1 *, const AhvTwi1IO *);
int ahv_twi1_stop(AhvTwi1 *);
/* Retry only our pending STOP and verify idle/high lines, without dropping
 * pin/clock leases. Needed before restoring a sensor after a bus failure.
 * No reset, pulses or STOP of another owner's transfer. */
int ahv_twi1_quiesce(AhvTwi1 *);
int ahv_twi1_read(void *, uint8_t address, uint8_t reg, uint8_t *, uint32_t);
int ahv_twi1_write(void *, uint8_t address, uint8_t reg,
                   const uint8_t *, uint32_t);
uint64_t ahv_twi1_counter(void *);
AhvSensorBus ahv_twi1_sensor_bus(AhvTwi1 *);
#endif
