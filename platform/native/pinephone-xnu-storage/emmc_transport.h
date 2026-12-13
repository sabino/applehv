/* SPDX-License-Identifier: MIT
 * A64 MMC2/eMMC transport. The caller prepares clocks, pins,
 * power and an identification-rate, one-bit host before calling init.
 */
#ifndef APPLEHV_A64_EMMC_TRANSPORT_H
#define APPLEHV_A64_EMMC_TRANSPORT_H

#include <stdint.h>

#define AHV_EMMC_SECTOR_BYTES 512u
#define AHV_EMMC_MMC2_PHYSICAL_BASE 0x01c11000u

typedef uint32_t (*AhvEmmcRead32)(void *context, uint32_t offset);
typedef void (*AhvEmmcWrite32)(void *context, uint32_t offset, uint32_t value);
typedef void (*AhvEmmcDelayUs)(void *context, uint32_t microseconds);

typedef struct {
    void *context;
    AhvEmmcRead32 read32;
    AhvEmmcWrite32 write32;
    /* Calibrated, blocking delay supplied by the board/platform. */
    AhvEmmcDelayUs delay_us;
    /* Per-wait bounded register observations, not a calibrated duration. */
    uint32_t max_polls;
} AhvEmmcIo;

typedef enum {
    AHV_EMMC_OK = 0,
    AHV_EMMC_BAD_ARGUMENT,
    AHV_EMMC_TIMEOUT,
    AHV_EMMC_CONTROLLER_ERROR,
    AHV_EMMC_CARD_ERROR,
    AHV_EMMC_UNSUPPORTED_CARD,
    AHV_EMMC_BOUNDS,
    AHV_EMMC_WRITE_PROTECTED,
    AHV_EMMC_VERIFY_FAILED
} AhvEmmcResult;

typedef struct {
    AhvEmmcIo io;
    uint32_t cid[4];
    uint32_t csd[4];
    uint32_t ocr;
    uint32_t sectors;
    uint32_t last_interrupt;
    uint32_t last_response;
    /* Calibrated delay spent observing card busy after the last CMD7/CMD24. */
    uint32_t last_busy_wait_us;
    uint32_t last_fifo_wait_us;
    uint32_t last_data_wait_us;
    uint32_t last_status;
    uint32_t last_data_words;
    uint32_t cache_size;
    uint8_t ext_csd_revision;
    uint8_t partition_config;
    uint8_t cache_control;
    uint8_t writes_armed;
    uint8_t failed_command;
    uint8_t ready;
} AhvEmmcCard;

/* No boot partition, RPMB, erase or cache-control writes are exposed.
 * On a failed sector transfer, ready is cleared; external reset/reinit is
 * required before another transfer because FIFO/card state is uncertain. */
AhvEmmcResult ahv_emmc_init_read_only(AhvEmmcCard *card, AhvEmmcIo io);
AhvEmmcResult ahv_emmc_read_user_sector(AhvEmmcCard *card, uint32_t lba,
                                        uint8_t sector[AHV_EMMC_SECTOR_BYTES]);
/* Explicit diagnostic opt-in. Requires CACHE_CTRL=0 (disabled), regardless
 * of the card's advertised cache capacity, and selected user area. Never
 * implies power-loss durability. */
AhvEmmcResult ahv_emmc_arm_user_writes(AhvEmmcCard *card);
/* CMD24 is followed by DATA_OVER, not-busy, CMD13 transfer-ready and CMD17
 * byte comparison. Any transfer uncertainty invalidates card.ready. */
AhvEmmcResult ahv_emmc_write_user_sector(AhvEmmcCard *card, uint32_t lba,
                                         const uint8_t sector[AHV_EMMC_SECTOR_BYTES]);
/* After the request queue drains, wait for DAT0/card-busy to clear and verify
 * CMD13 READY_FOR_DATA + TRAN before the platform arms a reset. */
AhvEmmcResult ahv_emmc_wait_user_ready(AhvEmmcCard *card);
/* Pure EXT_CSD decoder: accepts only selected user-area, sector-addressed media. */
AhvEmmcResult ahv_emmc_decode_ext_csd(const uint8_t ext_csd[512],
                                      uint32_t ocr, uint32_t *sectors,
                                      uint8_t *revision, uint8_t *partition);

#endif
