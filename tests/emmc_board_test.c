/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "emmc_board.h"

enum { MAX_REGISTERS = 24, MAX_WRITES = 96 };
typedef struct { uint32_t address, value; } Register;
typedef struct {
    Register regs[MAX_REGISTERS];
    Register writes[MAX_WRITES];
    unsigned used, write_count, update_count, update_reads;
    unsigned hang_update, hang_reset, reset_reads, ignore_gate_write;
    unsigned ignore_ntsr_write;
    unsigned power_ready_calls, power_ready;
    uint32_t delayed_us;
} Fake;

static Register *reg(Fake *fake, uint32_t address)
{
    for (unsigned i = 0; i < fake->used; i++)
        if (fake->regs[i].address == address) return &fake->regs[i];
    assert(fake->used < MAX_REGISTERS);
    Register *result = &fake->regs[fake->used++];
    result->address = address;
    result->value = 0xa5a5a5a5u;
    return result;
}

static uint32_t read32(void *context, uint32_t address)
{
    Fake *fake = context;
    if (address == AHV_EMMC_BOARD_MMC2_BASE && fake->reset_reads) {
        fake->reset_reads++;
        return fake->hang_reset || fake->reset_reads == 2 ? 7u : 0u;
    }
    if (address == AHV_EMMC_BOARD_MMC2_BASE + 0x18 &&
        fake->update_count) {
        fake->update_reads++;
        if (fake->hang_update == fake->update_count ||
            fake->update_reads == 1) return 0x80202000u;
        return 0x00202000u;
    }
    return reg(fake, address)->value;
}

static void write32(void *context, uint32_t address, uint32_t value)
{
    Fake *fake = context;
    assert(fake->write_count < MAX_WRITES);
    fake->writes[fake->write_count++] = (Register){address, value};
    /* The module is confined to PIO PC registers, MMC2, and three CCU
     * registers. An accidental card-data/write command fails this test. */
    assert((address >= AHV_EMMC_BOARD_PIO_BASE + 0x48 &&
            address <= AHV_EMMC_BOARD_PIO_BASE + 0x68) ||
           address == AHV_EMMC_BOARD_CCU_BASE + 0x60 ||
           address == AHV_EMMC_BOARD_CCU_BASE + 0x90 ||
           address == AHV_EMMC_BOARD_CCU_BASE + 0x2c0 ||
           (address >= AHV_EMMC_BOARD_MMC2_BASE &&
            address <= AHV_EMMC_BOARD_MMC2_BASE + 0x144));
    if (address == AHV_EMMC_BOARD_MMC2_BASE + 0x18) {
        assert(value == 0x80202000u); /* Update-clock, no card command. */
        fake->update_count++;
        fake->update_reads = 0;
    }
    if (address == AHV_EMMC_BOARD_MMC2_BASE) {
        assert(value == 7u);
        fake->reset_reads = 1;
    }
    if (!(fake->ignore_gate_write &&
          address == AHV_EMMC_BOARD_CCU_BASE + 0x60) &&
        !(fake->ignore_ntsr_write &&
          address == AHV_EMMC_BOARD_MMC2_BASE + 0x5c))
        reg(fake, address)->value = value;
}

static void delay_us(void *context, uint32_t microseconds)
{
    ((Fake *)context)->delayed_us += microseconds;
}

static int power_ready(void *context)
{
    Fake *fake = context;
    fake->power_ready_calls++;
    return fake->power_ready;
}

static AhvEmmcBoardIo io_for(Fake *fake)
{
    AhvEmmcBoardIo io = {fake, read32, write32, delay_us, power_ready, 1, 3};
    return io;
}

static void test_success_and_pin_preservation(void)
{
    Fake fake = {0};
    fake.power_ready = 1;
    const uint32_t cfg0_before = reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x48)->value;
    const uint32_t pull0_before = reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x64)->value;
    const uint32_t drv0_before = reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x5c)->value;
    AhvEmmcBoardState state;
    assert(ahv_emmc_board_prepare(&state, io_for(&fake)) == AHV_EMMC_BOARD_OK);
    assert(state.prepared && state.sample_delay_programmed &&
           state.stage == AHV_EMMC_BOARD_STAGE_READY);
    assert(state.data_clock_hz == 400000u);
    assert(fake.power_ready_calls == 1 && fake.update_count == 2);
    assert(fake.delayed_us == 1030u);
    assert(reg(&fake, AHV_EMMC_BOARD_CCU_BASE + 0x90)->value == 0x8002000eu);
    assert(reg(&fake, AHV_EMMC_BOARD_CCU_BASE + 0x60)->value & (1u << 10));
    assert(reg(&fake, AHV_EMMC_BOARD_CCU_BASE + 0x2c0)->value & (1u << 10));
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x0c)->value == 0);
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x04)->value & (1u << 16));
    assert((reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x04)->value & 255u) == 0);
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x5c)->value & (1u << 31));
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x144)->value == 0x80u);
    assert((reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x48)->value & (15u << 28)) ==
           (cfg0_before & (15u << 28))); /* PC7 */
    assert((reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x64)->value & (3u << 14)) ==
           (pull0_before & (3u << 14)));
    assert((reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x5c)->value & (3u << 14)) ==
           (drv0_before & (3u << 14)));
    for (unsigned pin = 5; pin <= 16; pin++) {
        if (pin == 7) continue;
        unsigned cfg_shift = (pin % 8u) * 4u;
        unsigned bit_shift = (pin % 16u) * 2u;
        assert(((reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x48 +
                     (pin / 8u) * 4u)->value >> cfg_shift) & 15u) == 3u);
        assert(((reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x64 +
                     (pin / 16u) * 4u)->value >> bit_shift) & 3u) == 1u);
        assert(((reg(&fake, AHV_EMMC_BOARD_PIO_BASE + 0x5c +
                     (pin / 16u) * 4u)->value >> bit_shift) & 3u) == 2u);
    }
    unsigned clock_writes = 0;
    for (unsigned i = 0; i < fake.write_count; i++)
        if (fake.writes[i].address == AHV_EMMC_BOARD_CCU_BASE + 0x90)
            assert(fake.writes[i].value ==
                   (clock_writes++ ? 0x8002000eu : 0x80000000u));
    assert(clock_writes == 2);
}
static void test_observed_loader_handoffs(void)
{
    /* Both loaders have MMC2 running at the same module-clock value. SD's
     * separate DMA gate/reset must remain untouched during host reset and
     * the bounded OSC24M identification/data-clock normalization. */
    for(unsigned sd=0;sd<2;++sd) {
        Fake fake={0};fake.power_ready=1;
        uint32_t bus=sd?0x4740u:0x4700u;
        reg(&fake,AHV_EMMC_BOARD_CCU_BASE+0x60)->value=bus;
        reg(&fake,AHV_EMMC_BOARD_CCU_BASE+0x2c0)->value=bus;
        reg(&fake,AHV_EMMC_BOARD_CCU_BASE+0x90)->value=0x8100000bu;
        AhvEmmcBoardState state;
        assert(ahv_emmc_board_prepare(&state,io_for(&fake))==AHV_EMMC_BOARD_OK);
        assert(state.prepared && state.data_clock_hz==400000u);
        assert(reg(&fake,AHV_EMMC_BOARD_CCU_BASE+0x60)->value==bus);
        assert(reg(&fake,AHV_EMMC_BOARD_CCU_BASE+0x2c0)->value==bus);
        assert(ahv_emmc_board_set_data_clock(&state,io_for(&fake),24000000u)==AHV_EMMC_BOARD_OK);
        assert(reg(&fake,AHV_EMMC_BOARD_CCU_BASE+0x60)->value==bus);
        assert(reg(&fake,AHV_EMMC_BOARD_CCU_BASE+0x2c0)->value==bus);
    }
}

static void test_post_identification_clock_and_fallback(void)
{
    Fake fake = {0};
    fake.power_ready = 1;
    AhvEmmcBoardState state;
    assert(ahv_emmc_board_prepare(&state, io_for(&fake)) == AHV_EMMC_BOARD_OK);
    unsigned prior_writes = fake.write_count;
    assert(ahv_emmc_board_set_data_clock(&state, io_for(&fake), 24000000u) ==
           AHV_EMMC_BOARD_OK);
    assert(state.data_clock_hz == 24000000u && fake.update_count == 4);
    assert(reg(&fake, AHV_EMMC_BOARD_CCU_BASE + 0x90)->value == 0x80000000u);
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x04)->value & (1u << 16));
    assert(!(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x04)->value & 255u));
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x0c)->value == 0);
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x144)->value == 0x80u);
    for (unsigned i = prior_writes; i < fake.write_count; i++) {
        uint32_t address = fake.writes[i].address;
        assert(address == AHV_EMMC_BOARD_MMC2_BASE + 0x04 ||
               address == AHV_EMMC_BOARD_MMC2_BASE + 0x18 ||
               address == AHV_EMMC_BOARD_MMC2_BASE + 0x38 ||
               address == AHV_EMMC_BOARD_CCU_BASE + 0x90);
    }
    assert(ahv_emmc_board_set_data_clock(&state, io_for(&fake), 400000u) ==
           AHV_EMMC_BOARD_OK);
    assert(state.data_clock_hz == 400000u && fake.update_count == 6);
    assert(reg(&fake, AHV_EMMC_BOARD_CCU_BASE + 0x90)->value == 0x8002000eu);
    assert(ahv_emmc_board_set_data_clock(&state, io_for(&fake), 123u) ==
           AHV_EMMC_BOARD_BAD_ARGUMENT);
    state.sample_delay_programmed = 0;
    assert(ahv_emmc_board_set_data_clock(&state, io_for(&fake), 24000000u) ==
           AHV_EMMC_BOARD_VERIFY_FAILED);
}

static void test_preconditions_issue_no_writes(void)
{
    Fake fake = {0};
    AhvEmmcBoardState state;
    AhvEmmcBoardIo io = io_for(&fake);
    io.exclusive_owner = 0;
    assert(ahv_emmc_board_prepare(&state, io) == AHV_EMMC_BOARD_BAD_ARGUMENT);
    assert(!fake.power_ready_calls && !fake.write_count && !state.prepared);
    io.exclusive_owner = 1;
    assert(ahv_emmc_board_prepare(&state, io) == AHV_EMMC_BOARD_NOT_READY);
    assert(fake.power_ready_calls == 1 && !fake.write_count && !state.prepared);
    io.max_update_polls = 0;
    assert(ahv_emmc_board_prepare(&state, io) == AHV_EMMC_BOARD_BAD_ARGUMENT);
    assert(fake.power_ready_calls == 1 && !fake.write_count);
    io.max_update_polls = 200001;
    assert(ahv_emmc_board_prepare(&state, io) == AHV_EMMC_BOARD_BAD_ARGUMENT);
    assert(!fake.write_count);
}

static void test_stuck_clock_and_failed_readback(void)
{
    for (unsigned stuck = 1; stuck <= 2; stuck++) {
        Fake fake = {0};
        fake.power_ready = 1;
        fake.hang_update = stuck;
        AhvEmmcBoardState state;
        assert(ahv_emmc_board_prepare(&state, io_for(&fake)) ==
               AHV_EMMC_BOARD_TIMEOUT);
        assert(!state.prepared && fake.update_count == stuck);
        assert(state.stage == (stuck == 1 ? AHV_EMMC_BOARD_STAGE_CLOCK_OFF :
                               AHV_EMMC_BOARD_STAGE_CLOCK_ON));
        assert(state.last_address == AHV_EMMC_BOARD_MMC2_BASE + 0x18);
    }
    Fake fake = {0};
    fake.power_ready = 1;
    fake.ignore_gate_write = 1;
    /* Initial bit 10 clear, so a write ignored by hardware is observable. */
    reg(&fake, AHV_EMMC_BOARD_CCU_BASE + 0x60)->value = 0;
    AhvEmmcBoardState state;
    assert(ahv_emmc_board_prepare(&state, io_for(&fake)) ==
           AHV_EMMC_BOARD_VERIFY_FAILED);
    assert(!state.prepared && state.stage == AHV_EMMC_BOARD_STAGE_BUS);
    assert(fake.update_count == 0);
}

static void test_a64_mmc2_ignores_ntsr_write(void)
{
    Fake fake = {0};
    fake.power_ready = 1;
    fake.ignore_ntsr_write = 1;
    reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x5c)->value = 0;
    AhvEmmcBoardState state;
    assert(ahv_emmc_board_prepare(&state, io_for(&fake)) == AHV_EMMC_BOARD_OK);
    assert(state.prepared && state.stage == AHV_EMMC_BOARD_STAGE_READY);
    assert(reg(&fake, AHV_EMMC_BOARD_MMC2_BASE + 0x5c)->value == 0);
    unsigned ntsr_writes = 0;
    for (unsigned i = 0; i < fake.write_count; i++)
        if (fake.writes[i].address == AHV_EMMC_BOARD_MMC2_BASE + 0x5c)
            ntsr_writes++;
    assert(ntsr_writes == 1);
}

static void test_stuck_host_reset_stops_before_clock_update(void)
{
    Fake fake = {0};
    fake.power_ready = 1;
    fake.hang_reset = 1;
    AhvEmmcBoardState state;
    assert(ahv_emmc_board_prepare(&state, io_for(&fake)) ==
           AHV_EMMC_BOARD_TIMEOUT);
    assert(!state.prepared && state.stage == AHV_EMMC_BOARD_STAGE_HOST_RESET);
    assert(state.last_address == AHV_EMMC_BOARD_MMC2_BASE);
    assert(fake.update_count == 0);
    assert(fake.delayed_us == 251000u);
}

int main(void)
{
    test_success_and_pin_preservation();
    test_observed_loader_handoffs();
    test_post_identification_clock_and_fallback();
    test_preconditions_issue_no_writes();
    test_stuck_clock_and_failed_readback();
    test_a64_mmc2_ignores_ntsr_write();
    test_stuck_host_reset_stops_before_clock_update();
    puts("emmc board preparation: PASS");
    return 0;
}
