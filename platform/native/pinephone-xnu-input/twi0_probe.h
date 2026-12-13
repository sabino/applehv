/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_TWI0_PROBE_H
#define APPLEHV_PINEPHONE_TWI0_PROBE_H

#include <stdint.h>

typedef struct {
    void *context;
    uint32_t (*read)(void *context, uint32_t offset);
    void (*write)(void *context, uint32_t offset, uint32_t value);
    uint64_t (*counter)(void *context);
    uint32_t stage_timeout_ticks;
} AhvTwi0ProbeIO;

typedef struct {
    uint32_t stage;
    uint32_t status;
    uint32_t control;
    uint32_t line_control;
    uint32_t recovery_pulses;
} AhvTwi0ProbeResult;

/* The address phase sets the GT917S register pointer. No configuration,
 * firmware, reset pin, or touch-status register is written. INT_EN stays off. */
int ahv_twi0_probe_read(const AhvTwi0ProbeIO *io, uint8_t address,
                        uint16_t register_address, uint8_t *data,
                        uint32_t length, AhvTwi0ProbeResult *result);

/* The sole touch-controller write permitted by this bridge: acknowledge a
 * fully read GT917S contact report with zero at 0x814e. */
int ahv_twi0_gt917s_clear(const AhvTwi0ProbeIO *io,
                           AhvTwi0ProbeResult *result);

#endif
