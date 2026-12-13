/* SPDX-License-Identifier: MIT
 * Original bounded PIO path for a prepared A64 MMC2 host and high-capacity
 * eMMC user area. Register definitions follow the A64 manual and the pinned
 * Linux/U-Boot sunxi MMC implementations; no external implementation is copied.
 */
#include "emmc_transport.h"

#include <stddef.h>

enum {
    GCTRL = 0x00, WIDTH = 0x0c, BLOCK_SIZE = 0x10, BYTE_COUNT = 0x14,
    COMMAND = 0x18, ARGUMENT = 0x1c, RESPONSE0 = 0x20, INTERRUPT_MASK = 0x30,
    RAW_INTERRUPT = 0x38, STATUS = 0x3c, FIFO = 0x200,
    COMMAND_DONE = 1u << 2, DATA_OVER = 1u << 3,
    FIFO_EMPTY = 1u << 2, FIFO_FULL = 1u << 3, CARD_BUSY = 1u << 9,
    RINT_ERRORS = 0xbfc2u, RESP = 1u << 6, LONG_RESP = 1u << 7,
    RESP_CRC = 1u << 8, DATA = 1u << 9, WAIT_PREVIOUS = 1u << 13,
    INIT_SEQUENCE = 1u << 15, WRITE = 1u << 10,
    OCR_SECTOR = 1u << 30,
    EXT_CSD_REV = 192, EXT_CSD_PART_CONFIG = 179, EXT_CSD_SEC_CNT = 212,
    EXT_CSD_CACHE_CTRL = 33, EXT_CSD_CACHE_SIZE = 249,
    MAX_CMD1_ATTEMPTS = 100, RETRY_DELAY_US = 10000,
    BUSY_SAMPLE_US = 100, WRITE_BUSY_TIMEOUT_US = 10000000,
    WRITE_DATA_TIMEOUT_US = 2000000
};

#define AHB_FIFO 0x80000000u
#define CMD_START 0x80000000u
#define OCR_READY 0x80000000u
/* R1 errors/status faults (bits 31..16, WP skip, erase reset, switch error),
 * excluding normal ready/current-state/exception-event fields. */
#define R1_ERRORS 0xffffa080u

static uint32_t rd(AhvEmmcCard *card, uint32_t offset)
{
    return card->io.read32(card->io.context, offset);
}

static void wr(AhvEmmcCard *card, uint32_t offset, uint32_t value)
{
    card->io.write32(card->io.context, offset, value);
}

static AhvEmmcResult wait_interrupt(AhvEmmcCard *card, uint32_t bit)
{
    for (uint32_t i = 0; i < card->io.max_polls; i++) {
        card->last_interrupt = rd(card, RAW_INTERRUPT);
        if (card->last_interrupt & RINT_ERRORS) return AHV_EMMC_CONTROLLER_ERROR;
        if (card->last_interrupt & bit) return AHV_EMMC_OK;
    }
    return AHV_EMMC_TIMEOUT;
}

static AhvEmmcResult wait_data_over(AhvEmmcCard *card)
{
    card->last_data_wait_us = 0;
    for (;;) {
        card->last_interrupt = rd(card, RAW_INTERRUPT);
        if (card->last_interrupt & RINT_ERRORS) return AHV_EMMC_CONTROLLER_ERROR;
        if (card->last_interrupt & DATA_OVER) return AHV_EMMC_OK;
        if (card->last_data_wait_us >= WRITE_DATA_TIMEOUT_US)
            return AHV_EMMC_TIMEOUT;
        card->io.delay_us(card->io.context, BUSY_SAMPLE_US);
        card->last_data_wait_us += BUSY_SAMPLE_US;
    }
}

static AhvEmmcResult wait_not_busy(AhvEmmcCard *card, uint32_t timeout_us)
{
    card->last_busy_wait_us = 0;
    for (;;) {
        if (!(rd(card, STATUS) & CARD_BUSY)) return AHV_EMMC_OK;
        if (card->last_busy_wait_us >= timeout_us) return AHV_EMMC_TIMEOUT;
        card->io.delay_us(card->io.context, BUSY_SAMPLE_US);
        card->last_busy_wait_us += BUSY_SAMPLE_US;
    }
}

static AhvEmmcResult issue(AhvEmmcCard *card, uint8_t number,
                           uint32_t argument, uint32_t flags,
                           uint8_t *data_out)
{
    card->failed_command = number;
    card->last_response = 0;
    card->last_interrupt = 0;
    wr(card, RAW_INTERRUPT, 0xffffffffu);
    if (data_out) {
        wr(card, BLOCK_SIZE, AHV_EMMC_SECTOR_BYTES);
        wr(card, BYTE_COUNT, AHV_EMMC_SECTOR_BYTES);
        wr(card, GCTRL, rd(card, GCTRL) | AHB_FIFO);
        flags |= DATA | WAIT_PREVIOUS;
    }
    wr(card, ARGUMENT, argument);
    wr(card, COMMAND, CMD_START | flags | number);

    /* The FIFO must be drained while the command's data phase is active. */
    if (data_out) {
        for (uint32_t word = 0; word < AHV_EMMC_SECTOR_BYTES / 4u; word++) {
            uint32_t status = 0;
            uint32_t spin;
            for (spin = 0; spin < card->io.max_polls; spin++) {
                card->last_interrupt = rd(card, RAW_INTERRUPT);
                if (card->last_interrupt & RINT_ERRORS)
                    return AHV_EMMC_CONTROLLER_ERROR;
                status = rd(card, STATUS);
                if (!(status & FIFO_EMPTY)) break;
            }
            if (spin == card->io.max_polls) return AHV_EMMC_TIMEOUT;
            uint32_t value = rd(card, FIFO);
            for (unsigned byte = 0; byte < 4; byte++)
                data_out[word * 4u + byte] = (uint8_t)(value >> (byte * 8u));
        }
    }
    AhvEmmcResult result = wait_interrupt(card, COMMAND_DONE);
    if (result != AHV_EMMC_OK) return result;
    if (flags & RESP) {
        card->last_response = rd(card, RESPONSE0);
        if (!(flags & LONG_RESP) && number != 1 &&
            (card->last_response & R1_ERRORS)) return AHV_EMMC_CARD_ERROR;
    }
    if (data_out) {
        result = wait_interrupt(card, DATA_OVER);
        if (result != AHV_EMMC_OK) return result;
    }
    return AHV_EMMC_OK;
}

AhvEmmcResult ahv_emmc_decode_ext_csd(const uint8_t ext_csd[512],
                                      uint32_t ocr, uint32_t *sectors,
                                      uint8_t *revision, uint8_t *partition)
{
    if (!ext_csd || !sectors || !revision || !partition)
        return AHV_EMMC_BAD_ARGUMENT;
    if ((ocr & (OCR_READY | OCR_SECTOR)) != (OCR_READY | OCR_SECTOR) ||
        ext_csd[EXT_CSD_REV] < 2 || (ext_csd[EXT_CSD_PART_CONFIG] & 7u))
        return AHV_EMMC_UNSUPPORTED_CARD;
    uint32_t count = (uint32_t)ext_csd[EXT_CSD_SEC_CNT] |
                     (uint32_t)ext_csd[EXT_CSD_SEC_CNT + 1] << 8 |
                     (uint32_t)ext_csd[EXT_CSD_SEC_CNT + 2] << 16 |
                     (uint32_t)ext_csd[EXT_CSD_SEC_CNT + 3] << 24;
    /* This path is deliberately restricted to high-capacity eMMC. */
    if (count <= 4194304u) return AHV_EMMC_UNSUPPORTED_CARD;
    *sectors = count;
    *revision = ext_csd[EXT_CSD_REV];
    *partition = ext_csd[EXT_CSD_PART_CONFIG];
    return AHV_EMMC_OK;
}

AhvEmmcResult ahv_emmc_init_read_only(AhvEmmcCard *card, AhvEmmcIo io)
{
    if (!card || !io.read32 || !io.write32 || !io.delay_us ||
        io.max_polls == 0 || io.max_polls > 1000000u)
        return AHV_EMMC_BAD_ARGUMENT;
    /* Keep the freestanding AArch32 provider independent of compiler-rt. */
    volatile uint8_t *bytes = (volatile uint8_t *)card;
    for (uint32_t i = 0; i < sizeof(*card); i++) bytes[i] = 0;
    card->io = io;
    card->failed_command = 0xffu;
    /* The caller owns CCU, pinmux, regulator and identification clock. */
    wr(card, INTERRUPT_MASK, 0);
    wr(card, WIDTH, 0); /* One-bit identification, no bus-width switch. */
    AhvEmmcResult result = issue(card, 0, 0, INIT_SEQUENCE, NULL);
    if (result != AHV_EMMC_OK) return result;
    uint32_t ocr = 0;
    unsigned attempt;
    for (attempt = 0; attempt < MAX_CMD1_ATTEMPTS; attempt++) {
        result = issue(card, 1, 0x40ff8000u, RESP, NULL);
        if (result != AHV_EMMC_OK) return result;
        ocr = card->last_response;
        if (ocr & OCR_READY) break;
        if (attempt + 1u < MAX_CMD1_ATTEMPTS)
            card->io.delay_us(card->io.context, RETRY_DELAY_US);
    }
    if (attempt == MAX_CMD1_ATTEMPTS) return AHV_EMMC_TIMEOUT;
    card->ocr = ocr;
    if (!(ocr & OCR_SECTOR)) return AHV_EMMC_UNSUPPORTED_CARD;
    result = issue(card, 2, 0, RESP | LONG_RESP | RESP_CRC, NULL);
    if (result != AHV_EMMC_OK) return result;
    for (unsigned i = 0; i < 4; i++)
        card->cid[i] = rd(card, RESPONSE0 + 4u * (3u - i));
    result = issue(card, 3, 0x00010000u, RESP | RESP_CRC, NULL);
    if (result != AHV_EMMC_OK) return result;
    result = issue(card, 9, 0x00010000u, RESP | LONG_RESP | RESP_CRC, NULL);
    if (result != AHV_EMMC_OK) return result;
    for (unsigned i = 0; i < 4; i++)
        card->csd[i] = rd(card, RESPONSE0 + 4u * (3u - i));
    result = issue(card, 7, 0x00010000u, RESP | RESP_CRC, NULL);
    if (result != AHV_EMMC_OK) return result;
    result = wait_not_busy(card, WRITE_BUSY_TIMEOUT_US);
    if (result != AHV_EMMC_OK) return result;
    /* Selection must put the card in transfer state before data commands. */
    unsigned transfer_attempt;
    for (transfer_attempt = 0; transfer_attempt < MAX_CMD1_ATTEMPTS;
         transfer_attempt++) {
        result = issue(card, 13, 0x00010000u, RESP | RESP_CRC, NULL);
        if (result != AHV_EMMC_OK) return result;
        if ((card->last_response & 0x1f00u) == 0x0900u) break;
        if (transfer_attempt + 1u < MAX_CMD1_ATTEMPTS)
            card->io.delay_us(card->io.context, RETRY_DELAY_US);
    }
    if (transfer_attempt == MAX_CMD1_ATTEMPTS) return AHV_EMMC_TIMEOUT;
    uint8_t ext_csd[AHV_EMMC_SECTOR_BYTES];
    result = issue(card, 8, 0, RESP | RESP_CRC, ext_csd);
    if (result != AHV_EMMC_OK) return result;
    result = ahv_emmc_decode_ext_csd(ext_csd, card->ocr, &card->sectors,
                                     &card->ext_csd_revision,
                                     &card->partition_config);
    if (result != AHV_EMMC_OK) return result;
    card->cache_control = ext_csd[EXT_CSD_CACHE_CTRL];
    card->cache_size = (uint32_t)ext_csd[EXT_CSD_CACHE_SIZE] |
                       (uint32_t)ext_csd[EXT_CSD_CACHE_SIZE + 1] << 8 |
                       (uint32_t)ext_csd[EXT_CSD_CACHE_SIZE + 2] << 16 |
                       (uint32_t)ext_csd[EXT_CSD_CACHE_SIZE + 3] << 24;
    card->ready = 1;
    card->failed_command = 0xffu;
    return AHV_EMMC_OK;
}

AhvEmmcResult ahv_emmc_read_user_sector(AhvEmmcCard *card, uint32_t lba,
                                        uint8_t sector[AHV_EMMC_SECTOR_BYTES])
{
    if (!card || !sector) return AHV_EMMC_BAD_ARGUMENT;
    if (!card->ready) return AHV_EMMC_UNSUPPORTED_CARD;
    if (lba >= card->sectors) return AHV_EMMC_BOUNDS;
    /* Sector-addressed CMD17 argument is LBA, never LBA*512. */
    AhvEmmcResult result = issue(card, 17, lba, RESP | RESP_CRC, sector);
    if (result == AHV_EMMC_OK) card->failed_command = 0xffu;
    else card->ready = 0;
    return result;
}

AhvEmmcResult ahv_emmc_arm_user_writes(AhvEmmcCard *card)
{
    if (!card) return AHV_EMMC_BAD_ARGUMENT;
    card->writes_armed = 0;
    if (!card->ready || (card->partition_config & 7u))
        return AHV_EMMC_UNSUPPORTED_CARD;
    /* CACHE_SIZE describes a capability; CACHE_CTRL=0 means it is disabled.
     * No CMD6 cache control or FLUSH_CACHE implementation exists here. */
    if (card->cache_control)
        return AHV_EMMC_UNSUPPORTED_CARD;
    card->writes_armed = 1;
    return AHV_EMMC_OK;
}

AhvEmmcResult ahv_emmc_write_user_sector(AhvEmmcCard *card, uint32_t lba,
                                         const uint8_t sector[AHV_EMMC_SECTOR_BYTES])
{
    if (!card || !sector) return AHV_EMMC_BAD_ARGUMENT;
    if (!card->ready) return AHV_EMMC_UNSUPPORTED_CARD;
    if (!card->writes_armed) return AHV_EMMC_WRITE_PROTECTED;
    if (lba >= card->sectors) return AHV_EMMC_BOUNDS;

    card->failed_command = 24;
    card->last_interrupt = 0;
    card->last_response = 0;
    card->last_data_words = 0;
    card->last_fifo_wait_us = 0;
    card->last_data_wait_us = 0;
    card->last_busy_wait_us = 0;
    wr(card, RAW_INTERRUPT, 0xffffffffu);
    wr(card, BLOCK_SIZE, AHV_EMMC_SECTOR_BYTES);
    wr(card, BYTE_COUNT, AHV_EMMC_SECTOR_BYTES);
    wr(card, GCTRL, rd(card, GCTRL) | AHB_FIFO);
    wr(card, ARGUMENT, lba); /* High-capacity eMMC uses sector addresses. */
    wr(card, COMMAND, CMD_START | WAIT_PREVIOUS | RESP | RESP_CRC |
                      DATA | WRITE | 24u);
    AhvEmmcResult result = wait_interrupt(card, COMMAND_DONE);
    if (result != AHV_EMMC_OK) goto failed;
    card->last_response = rd(card, RESPONSE0);
    if (card->last_response & R1_ERRORS) {
        result = AHV_EMMC_CARD_ERROR;
        goto failed;
    }
    for (uint32_t word = 0; word < AHV_EMMC_SECTOR_BYTES / 4u; word++) {
        for (;;) {
            card->last_interrupt = rd(card, RAW_INTERRUPT);
            if (card->last_interrupt & RINT_ERRORS) {
                result = AHV_EMMC_CONTROLLER_ERROR;
                goto failed;
            }
            card->last_status = rd(card, STATUS);
            if (!(card->last_status & FIFO_FULL)) break;
            if (card->last_fifo_wait_us >= WRITE_DATA_TIMEOUT_US) {
                result = AHV_EMMC_TIMEOUT;
                goto failed;
            }
            card->io.delay_us(card->io.context, BUSY_SAMPLE_US);
            card->last_fifo_wait_us += BUSY_SAMPLE_US;
        }
        uint32_t at = word * 4u;
        uint32_t value = (uint32_t)sector[at] |
                         (uint32_t)sector[at + 1u] << 8 |
                         (uint32_t)sector[at + 2u] << 16 |
                         (uint32_t)sector[at + 3u] << 24;
        wr(card, FIFO, value);
        card->last_data_words++;
    }
    result = wait_data_over(card);
    if (result != AHV_EMMC_OK) goto failed;
    result = wait_not_busy(card, WRITE_BUSY_TIMEOUT_US);
    if (result != AHV_EMMC_OK) goto failed;
    result = issue(card, 13, 0x00010000u, RESP | RESP_CRC, NULL);
    if (result != AHV_EMMC_OK) goto failed;
    if ((card->last_response & 0x1f00u) != 0x0900u) {
        result = AHV_EMMC_CARD_ERROR;
        goto failed;
    }
    uint8_t observed[AHV_EMMC_SECTOR_BYTES];
    result = ahv_emmc_read_user_sector(card, lba, observed);
    if (result != AHV_EMMC_OK) goto failed;
    for (unsigned byte = 0; byte < AHV_EMMC_SECTOR_BYTES; byte++) {
        if (observed[byte] != sector[byte]) {
            result = AHV_EMMC_VERIFY_FAILED;
            goto failed;
        }
    }
    card->failed_command = 0xffu;
    return AHV_EMMC_OK;
failed:
    card->ready = 0;
    return result;
}

AhvEmmcResult ahv_emmc_wait_user_ready(AhvEmmcCard *card)
{
    if (!card) return AHV_EMMC_BAD_ARGUMENT;
    if (!card->ready || (card->partition_config & 7u))
        return AHV_EMMC_UNSUPPORTED_CARD;
    AhvEmmcResult result = wait_not_busy(card, WRITE_BUSY_TIMEOUT_US);
    if (result != AHV_EMMC_OK) goto failed;
    result = issue(card, 13, 0x00010000u, RESP | RESP_CRC, NULL);
    if (result != AHV_EMMC_OK) goto failed;
    if ((card->last_response & 0x1f00u) != 0x0900u) {
        result = AHV_EMMC_CARD_ERROR;
        goto failed;
    }
    card->failed_command = 0xffu;
    return AHV_EMMC_OK;
failed:
    card->ready = 0;
    return result;
}
