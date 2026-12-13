/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_A64_PIO_H
#define APPLEHV_PINEPHONE_A64_PIO_H

#include <stdint.h>

#define AHV_A64_PIO_BASE 0x01c20800u

typedef int (*AhvA64PioRead32)(void *context, uint32_t address,
                               uint32_t *value);
typedef int (*AhvA64PioWrite32)(void *context, uint32_t address,
                                uint32_t value);

typedef struct {
    void *context;
    AhvA64PioRead32 read32;
    AhvA64PioWrite32 write32;
} AhvA64PioIo;

typedef enum {
    AHV_A64_PIO_OK = 0,
    AHV_A64_PIO_BAD_ARGUMENT,
    AHV_A64_PIO_UNSUPPORTED_PIN,
    AHV_A64_PIO_IO_ERROR,
    AHV_A64_PIO_VERIFY_FAILED,
    AHV_A64_PIO_WRONG_MODE
} AhvA64PioResult;

/* This deliberately supports only the PinePhone touch wiring: PH4 input
 * (GT917S interrupt/status polling) and PH11 reset output. Other pins and
 * alternate-function/EINT setup are outside this module's contract. */
AhvA64PioResult ahv_a64_pio_configure_ph_input(const AhvA64PioIo *io,
                                               uint32_t pin);
AhvA64PioResult ahv_a64_pio_read_ph_input(const AhvA64PioIo *io,
                                          uint32_t pin, uint8_t *high);

/* The caller supplies the initial reset line level. This writes the output
 * latch first, then selects GPIO output mode, preserving every other field. */
AhvA64PioResult ahv_a64_pio_configure_ph_reset_output(
    const AhvA64PioIo *io, uint32_t pin, uint8_t initial_high);
AhvA64PioResult ahv_a64_pio_write_ph_reset(const AhvA64PioIo *io,
                                            uint32_t pin, uint8_t high);

#endif
