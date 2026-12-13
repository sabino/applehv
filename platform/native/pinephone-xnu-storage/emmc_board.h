/* SPDX-License-Identifier: MIT
 * Bounded A64 PinePhone MMC2 board preparation for read-only card discovery.
 * No card command or media write is issued here.
 */
#ifndef APPLEHV_A64_EMMC_BOARD_H
#define APPLEHV_A64_EMMC_BOARD_H

#include <stdint.h>

#define AHV_EMMC_BOARD_PIO_BASE 0x01c20800u
#define AHV_EMMC_BOARD_CCU_BASE 0x01c20000u
#define AHV_EMMC_BOARD_MMC2_BASE 0x01c11000u

typedef uint32_t (*AhvEmmcBoardRead32)(void *context, uint32_t physical_address);
typedef void (*AhvEmmcBoardWrite32)(void *context, uint32_t physical_address,
                                    uint32_t value);
typedef void (*AhvEmmcBoardDelayUs)(void *context, uint32_t microseconds);
/* Must affirm the eMMC and PC I/O bank supplies are ready at this handoff. */
typedef int (*AhvEmmcBoardPowerReady)(void *context);

typedef struct {
    void *context;
    AhvEmmcBoardRead32 read32;
    AhvEmmcBoardWrite32 write32;
    AhvEmmcBoardDelayUs delay_us;
    AhvEmmcBoardPowerReady power_ready;
    /* Caller asserts no other firmware, OS, or USB mass-storage owner uses MMC2. */
    uint8_t exclusive_owner;
    /* Clock-update observations, each separated by a calibrated 10 us delay. */
    uint32_t max_update_polls;
} AhvEmmcBoardIo;

typedef enum {
    AHV_EMMC_BOARD_OK = 0,
    AHV_EMMC_BOARD_BAD_ARGUMENT,
    AHV_EMMC_BOARD_NOT_READY,
    AHV_EMMC_BOARD_VERIFY_FAILED,
    AHV_EMMC_BOARD_TIMEOUT
} AhvEmmcBoardResult;

typedef enum {
    AHV_EMMC_BOARD_STAGE_NONE = 0,
    AHV_EMMC_BOARD_STAGE_POWER,
    AHV_EMMC_BOARD_STAGE_PINS,
    AHV_EMMC_BOARD_STAGE_BUS,
    AHV_EMMC_BOARD_STAGE_HOST_RESET,
    AHV_EMMC_BOARD_STAGE_CLOCK_OFF,
    AHV_EMMC_BOARD_STAGE_MODULE_CLOCK,
    AHV_EMMC_BOARD_STAGE_CLOCK_ON,
    AHV_EMMC_BOARD_STAGE_WIDTH,
    AHV_EMMC_BOARD_STAGE_READY
} AhvEmmcBoardStage;

typedef struct {
    AhvEmmcBoardStage stage;
    uint32_t last_address;
    uint32_t last_value;
    uint32_t data_clock_hz;
    uint8_t prepared;
    uint8_t sample_delay_programmed;
} AhvEmmcBoardState;

/* On any failure prepared remains zero. A partial host change requires an
 * external reset/review before retry; this API does not unwind hardware.
 * Success only permits the separate read-only card identity/sector reader.
 */
AhvEmmcBoardResult ahv_emmc_board_prepare(AhvEmmcBoardState *state,
                                           AhvEmmcBoardIo io);

/* After card identification, select the 24 MHz oscillator directly for a
 * 24 MHz (~25 MHz) one-bit data clock. 400 kHz is the recovery setting.
 * Neither selection changes the card's mode or issues a card command. */
AhvEmmcBoardResult ahv_emmc_board_set_data_clock(AhvEmmcBoardState *state,
                                                  AhvEmmcBoardIo io,
                                                  uint32_t hz);

#endif
