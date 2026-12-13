/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "emmc_transport.h"

enum { RINT = 0x38, STATUS = 0x3c, FIFO = 0x200, ARG = 0x1c, CMD = 0x18 };

typedef struct {
    uint32_t argument;
    uint32_t response[4];
    uint32_t commands[128];
    uint32_t arguments[128];
    unsigned count;
    unsigned ocr_attempts;
    unsigned fifo_word;
    unsigned fifo_waits;
    unsigned suppress_done;
    unsigned inject_error;
    unsigned busy_forever;
    unsigned busy_samples_remaining;
    unsigned fifo_full_samples_remaining;
    unsigned data_over_samples_remaining;
    unsigned fifo_stall;
    unsigned never_ready;
    unsigned card_error_command;
    unsigned suppress_data_over;
    unsigned drop_write;
    unsigned fifo_full;
    unsigned not_ready_after_write;
    unsigned current_command;
    uint32_t delayed_us;
    uint8_t ext_csd[512];
    uint8_t sector[512];
    uint8_t written[512];
} Fake;

static uint32_t read32(void *context, uint32_t offset)
{
    Fake *fake = context;
    if (offset == RINT) {
        if (fake->data_over_samples_remaining &&
            fake->current_command == 24 && fake->fifo_word == 128u) {
            fake->data_over_samples_remaining--;
            return 0x04u;
        }
        return fake->inject_error ? 0x80u :
               fake->suppress_done ? 0u :
               (fake->suppress_data_over && fake->current_command == 24 &&
                fake->fifo_word == 128u) ? 0x04u : 0x0cu;
    }
    if (offset == STATUS) {
        if (fake->busy_forever && fake->current_command == 7) return 0x200u;
        if (fake->busy_forever && fake->current_command == 24 &&
            fake->fifo_word == 128u) return 0x200u;
        if (fake->current_command == 24 && fake->fifo_word == 128u &&
            fake->busy_samples_remaining) {
            fake->busy_samples_remaining--;
            return 0x200u;
        }
        if (fake->fifo_full && fake->current_command == 24) return 8u;
        if (fake->fifo_full_samples_remaining &&
            fake->current_command == 24) {
            fake->fifo_full_samples_remaining--;
            return 8u;
        }
        if (fake->fifo_stall &&
            (fake->current_command == 8 || fake->current_command == 17))
            return 4u;
        if (fake->fifo_waits++ % 3u == 0u &&
            (fake->current_command == 8 || fake->current_command == 17))
            return 4u;
        return 0;
    }
    if (offset >= 0x20 && offset <= 0x2c)
        return fake->response[(offset - 0x20u) / 4u];
    if (offset == FIFO) {
        const uint8_t *bytes = fake->current_command == 8 ?
                               fake->ext_csd : fake->sector;
        unsigned at = fake->fifo_word++ * 4u;
        assert(at + 3u < 512u);
        return (uint32_t)bytes[at] | (uint32_t)bytes[at + 1u] << 8 |
               (uint32_t)bytes[at + 2u] << 16 |
               (uint32_t)bytes[at + 3u] << 24;
    }
    return 0;
}

static void write32(void *context, uint32_t offset, uint32_t value)
{
    Fake *fake = context;
    if (offset == ARG) fake->argument = value;
    if (offset == FIFO) {
        assert(fake->current_command == 24 && fake->fifo_word < 128u);
        unsigned at = fake->fifo_word++ * 4u;
        for (unsigned byte = 0; byte < 4; byte++)
            fake->written[at + byte] = (uint8_t)(value >> (byte * 8u));
        if (fake->fifo_word == 128u && !fake->drop_write)
            memcpy(fake->sector, fake->written, 512);
        return;
    }
    if (offset != CMD) return;
    unsigned number = value & 0x3fu;
    assert(fake->count < 128u);
    fake->commands[fake->count] = value;
    fake->arguments[fake->count++] = fake->argument;
    fake->current_command = number;
    fake->fifo_word = 0;
    fake->fifo_waits = 0;
    fake->response[0] = 0;
    if (number == 1) {
        fake->ocr_attempts++;
        fake->response[0] = !fake->never_ready && fake->ocr_attempts >= 2 ?
                            0xc0ff8000u : 0x40ff8000u;
    } else if (number == 2 || number == 9) {
        fake->response[0] = 0x11223344u;
        fake->response[1] = 0x55667788u;
        fake->response[2] = 0x99aabbccu;
        fake->response[3] = 0xddeeff00u;
    } else if (number == 13) {
        fake->response[0] = fake->not_ready_after_write ? 0x800u :
                            0x900u; /* READY_FOR_DATA, TRAN state. */
    }
    if (number == fake->card_error_command) fake->response[0] = 1u << 22;
}

static void delay_us(void *context, uint32_t microseconds)
{
    Fake *fake = context;
    fake->delayed_us += microseconds;
}

static Fake valid_fake(void)
{
    Fake fake = {0};
    fake.ext_csd[192] = 8; /* EXT_CSD revision. */
    fake.ext_csd[179] = 0x40; /* Boot settings retained; user area selected. */
    uint32_t blocks = 62521344u; /* Approximately 29.8 GiB, above 4 GiB. */
    for (unsigned i = 0; i < 4; i++)
        fake.ext_csd[212 + i] = (uint8_t)(blocks >> (i * 8u));
    for (unsigned i = 0; i < 512; i++) fake.sector[i] = (uint8_t)(i ^ 0x5au);
    return fake;
}

static AhvEmmcIo io_for(Fake *fake, uint32_t polls)
{
    return (AhvEmmcIo){fake, read32, write32, delay_us, polls};
}

static void test_identity_and_sector_read(void)
{
    Fake fake = valid_fake();
    AhvEmmcCard card;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 5)) == AHV_EMMC_OK);
    assert(card.ready && card.sectors == 62521344u);
    assert(card.ocr == 0xc0ff8000u && card.ext_csd_revision == 8);
    assert(fake.delayed_us == 10000u);
    assert(card.partition_config == 0x40 && card.cid[0] == 0xddeeff00u);
    assert(card.csd[3] == 0x11223344u);
    const unsigned expected[] = {0, 1, 1, 2, 3, 9, 7, 13, 8};
    assert(fake.count == sizeof(expected) / sizeof(expected[0]));
    for (unsigned i = 0; i < fake.count; i++)
        assert((fake.commands[i] & 0x3fu) == expected[i]);
    assert(fake.arguments[4] == 0x00010000u);
    assert(fake.arguments[5] == 0x00010000u);
    assert(fake.arguments[6] == 0x00010000u);
    assert((fake.commands[8] & (1u << 9)) != 0); /* MMC CMD8 is data. */
    uint8_t sector[512] = {0};
    assert(ahv_emmc_read_user_sector(&card, 9000000u, sector) == AHV_EMMC_OK);
    assert(memcmp(sector, fake.sector, 512) == 0);
    assert(fake.arguments[fake.count - 1] == 9000000u); /* LBA, not bytes. */
    assert((fake.commands[fake.count - 1] & 0x3fu) == 17);
    unsigned count = fake.count;
    assert(ahv_emmc_read_user_sector(&card, card.sectors, sector) ==
           AHV_EMMC_BOUNDS);
    assert(fake.count == count);
    fake.inject_error = 1;
    assert(ahv_emmc_read_user_sector(&card, 0, sector) ==
           AHV_EMMC_CONTROLLER_ERROR);
    assert(!card.ready);
    count = fake.count;
    assert(ahv_emmc_read_user_sector(&card, 0, sector) ==
           AHV_EMMC_UNSUPPORTED_CARD);
    assert(fake.count == count);
    for (unsigned i = 0; i < count; i++) {
        unsigned number = fake.commands[i] & 0x3fu;
        assert(number != 6 && number != 24 && number != 25);
    }
}

static void test_rejections_and_bounded_failures(void)
{
    Fake fake = valid_fake();
    AhvEmmcCard card = {0};
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 0)) ==
           AHV_EMMC_BAD_ARGUMENT);
    AhvEmmcIo no_clock = io_for(&fake, 3);
    no_clock.delay_us = NULL;
    assert(ahv_emmc_init_read_only(&card, no_clock) ==
           AHV_EMMC_BAD_ARGUMENT);
    assert(fake.count == 0);
    uint32_t blocks = 0;
    uint8_t revision = 0, partition = 0;
    assert(ahv_emmc_decode_ext_csd(fake.ext_csd, 0xc0000000u,
                                   &blocks, &revision, &partition) ==
           AHV_EMMC_OK);
    fake.ext_csd[179] = 1; /* Boot partition access, not user area. */
    assert(ahv_emmc_decode_ext_csd(fake.ext_csd, 0xc0000000u,
                                   &blocks, &revision, &partition) ==
           AHV_EMMC_UNSUPPORTED_CARD);
    fake.ext_csd[179] = 0;
    assert(ahv_emmc_decode_ext_csd(fake.ext_csd, 0x80000000u,
                                   &blocks, &revision, &partition) ==
           AHV_EMMC_UNSUPPORTED_CARD);
    fake.ext_csd[192] = 1;
    assert(ahv_emmc_decode_ext_csd(fake.ext_csd, 0xc0000000u,
                                   &blocks, &revision, &partition) ==
           AHV_EMMC_UNSUPPORTED_CARD);
    fake = valid_fake();
    fake.inject_error = 1;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 5)) ==
           AHV_EMMC_CONTROLLER_ERROR);
    assert(card.failed_command == 0);
    fake = valid_fake();
    fake.suppress_done = 1;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) ==
           AHV_EMMC_TIMEOUT);
    fake = valid_fake();
    fake.busy_forever = 1;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) ==
           AHV_EMMC_TIMEOUT);
    assert(card.failed_command == 7);
    fake = valid_fake();
    fake.fifo_stall = 1;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) ==
           AHV_EMMC_TIMEOUT);
    assert(card.failed_command == 8);
    fake = valid_fake();
    fake.never_ready = 1;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) ==
           AHV_EMMC_TIMEOUT);
    assert(fake.count == 101u && card.failed_command == 1);
    assert(fake.delayed_us == 990000u);
    fake = valid_fake();
    fake.card_error_command = 3;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) ==
           AHV_EMMC_CARD_ERROR);
    assert(card.failed_command == 3);
    uint8_t sector[512];
    assert(ahv_emmc_read_user_sector(&card, 0, sector) ==
           AHV_EMMC_UNSUPPORTED_CARD);
}

static void test_opt_in_single_sector_write(void)
{
    Fake fake = valid_fake();
    AhvEmmcCard card;
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 5)) == AHV_EMMC_OK);
    uint8_t changed[512];
    for (unsigned i = 0; i < 512; i++) changed[i] = (uint8_t)(i + 17u);
    unsigned before = fake.count;
    assert(ahv_emmc_write_user_sector(&card, 2048, changed) ==
           AHV_EMMC_WRITE_PROTECTED);
    assert(fake.count == before);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    assert(card.writes_armed && !card.cache_size && !card.cache_control);
    fake.busy_samples_remaining = 25;
    fake.fifo_full_samples_remaining = 25;
    fake.data_over_samples_remaining = 10;
    assert(ahv_emmc_write_user_sector(&card, 2048, changed) == AHV_EMMC_OK);
    assert(card.last_data_words == 128u);
    assert(card.last_fifo_wait_us == 2500u);
    assert(card.last_data_wait_us == 1000u);
    assert(card.last_busy_wait_us == 2500u);
    assert(fake.delayed_us == 16000u);
    assert(card.ready && fake.count == before + 3u);
    assert((fake.commands[before] & 0x7ffu) == (24u | 0x740u));
    assert(fake.arguments[before] == 2048u);
    assert((fake.commands[before + 1u] & 0x3fu) == 13u);
    assert((fake.commands[before + 2u] & 0x3fu) == 17u);
    assert(memcmp(fake.sector, changed, 512) == 0);
    assert(ahv_emmc_write_user_sector(&card, card.sectors, changed) ==
           AHV_EMMC_BOUNDS);
    assert(fake.count == before + 3u);
}

static void test_write_fail_closed(void)
{
    uint8_t changed[512];
    memset(changed, 0xa7, sizeof(changed));
    Fake fake = valid_fake();
    AhvEmmcCard card;
    fake.ext_csd[249] = 1; /* Supported cache, disabled by CACHE_CTRL. */
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    assert(card.writes_armed);
    fake = valid_fake();
    fake.ext_csd[33] = 1; /* Cache enabled is unsupported. */
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_UNSUPPORTED_CARD);

    fake = valid_fake();
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    fake.card_error_command = 24;
    assert(ahv_emmc_write_user_sector(&card, 1, changed) == AHV_EMMC_CARD_ERROR);
    assert(!card.ready && fake.fifo_word == 0);

    fake = valid_fake();
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    fake.fifo_full = 1;
    assert(ahv_emmc_write_user_sector(&card, 1, changed) == AHV_EMMC_TIMEOUT);
    assert(card.last_data_words == 0u);
    assert(card.last_fifo_wait_us == 2000000u);
    assert(!card.ready);

    fake = valid_fake();
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    fake.suppress_data_over = 1;
    assert(ahv_emmc_write_user_sector(&card, 1, changed) == AHV_EMMC_TIMEOUT);
    assert(card.last_data_words == 128u);
    assert(card.last_data_wait_us == 2000000u);
    assert(!card.ready);

    fake = valid_fake();
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    fake.busy_forever = 1;
    assert(ahv_emmc_write_user_sector(&card, 1, changed) == AHV_EMMC_TIMEOUT);
    assert(card.last_busy_wait_us == 10000000u);
    assert(fake.delayed_us == 10010000u);
    assert(!card.ready);

    fake = valid_fake();
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    fake.not_ready_after_write = 1;
    assert(ahv_emmc_write_user_sector(&card, 1, changed) == AHV_EMMC_CARD_ERROR);
    assert(!card.ready);

    fake = valid_fake();
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    assert(ahv_emmc_arm_user_writes(&card) == AHV_EMMC_OK);
    fake.drop_write = 1;
    assert(ahv_emmc_write_user_sector(&card, 1, changed) ==
           AHV_EMMC_VERIFY_FAILED);
    assert(!card.ready);
}

static void test_shutdown_ready_check(void)
{
    Fake fake = valid_fake();
    AhvEmmcCard card;
    assert(ahv_emmc_wait_user_ready(NULL) == AHV_EMMC_BAD_ARGUMENT);
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    unsigned before = fake.count;
    fake.current_command = 24;
    fake.busy_samples_remaining = 3;
    assert(ahv_emmc_wait_user_ready(&card) == AHV_EMMC_OK);
    assert(card.last_busy_wait_us == 300u);
    assert(fake.count == before + 1u &&
           (fake.commands[before] & 0x3fu) == 13u);
    assert(fake.arguments[before] == 0x00010000u);

    fake.current_command = 24;
    fake.busy_forever = 1;
    fake.fifo_word = 128;
    before = fake.count;
    assert(ahv_emmc_wait_user_ready(&card) == AHV_EMMC_TIMEOUT);
    assert(!card.ready && fake.count == before);

    fake = valid_fake();
    assert(ahv_emmc_init_read_only(&card, io_for(&fake, 3)) == AHV_EMMC_OK);
    fake.not_ready_after_write = 1;
    assert(ahv_emmc_wait_user_ready(&card) == AHV_EMMC_CARD_ERROR);
    assert(!card.ready && card.failed_command == 13);
}

int main(void)
{
    test_identity_and_sector_read();
    test_rejections_and_bounded_failures();
    test_opt_in_single_sector_write();
    test_write_fail_closed();
    test_shutdown_ready_check();
    puts("emmc_transport_test: PASS");
    return 0;
}
