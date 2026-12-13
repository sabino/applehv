/* SPDX-License-Identifier: MIT */
#include "emmc_board.h"

enum {
    PC_CFG0 = 0x48, PC_DRV0 = 0x5c, PC_PULL0 = 0x64,
    CCU_AHB_GATE0 = 0x60, CCU_MMC2_CLK = 0x90, CCU_AHB_RESET0 = 0x2c0,
    MMC_GCTRL = 0x00, MMC_CLKCR = 0x04, MMC_WIDTH = 0x0c,
    MMC_CMD = 0x18, MMC_RINT = 0x38, MMC_NTSR = 0x5c,
    MMC_SAMP_DL = 0x144,
    MMC2_BUS_BIT = 1u << 10, MMC_CLK_ENABLE = 1u << 16,
    MMC_RESET_BITS = 7u, MMC_RESET_POLL_LIMIT = 25000u
};

static const uint32_t MMC_CMD_START = 1u << 31;
static const uint32_t MMC_UPDATE_CLOCK = (1u << 31) | (1u << 21) | (1u << 13);
static const uint32_t MMC_MODULE_24MHZ = 0x80000000u;
static const uint32_t MMC_MODULE_400KHZ = 0x8002000eu;
static const uint32_t MMC_MODULE_FIELDS =
    (1u << 31) | (3u << 24) | (3u << 16) | 15u;

static uint32_t reg_read(AhvEmmcBoardIo *io, AhvEmmcBoardState *state,
                         uint32_t address)
{
    state->last_address = address;
    state->last_value = io->read32(io->context, address);
    return state->last_value;
}

static AhvEmmcBoardResult write_checked(AhvEmmcBoardIo *io,
                                         AhvEmmcBoardState *state,
                                         uint32_t address, uint32_t value,
                                         uint32_t mask)
{
    io->write32(io->context, address, value);
    return (reg_read(io, state, address) & mask) == (value & mask) ?
           AHV_EMMC_BOARD_OK : AHV_EMMC_BOARD_VERIFY_FAILED;
}

static AhvEmmcBoardResult pin_field(AhvEmmcBoardIo *io,
                                     AhvEmmcBoardState *state,
                                     uint32_t pin, uint32_t first_offset,
                                     uint32_t pins_per_register,
                                     uint32_t bits_per_pin, uint32_t value)
{
    uint32_t address = AHV_EMMC_BOARD_PIO_BASE + first_offset +
                       4u * (pin / pins_per_register);
    uint32_t shift = (pin % pins_per_register) * bits_per_pin;
    uint32_t mask = ((1u << bits_per_pin) - 1u) << shift;
    uint32_t prior = reg_read(io, state, address);
    return write_checked(io, state, address,
                         (prior & ~mask) | (value << shift), mask);
}

static AhvEmmcBoardResult prepare_pins(AhvEmmcBoardIo *io,
                                        AhvEmmcBoardState *state)
{
    /* PinePhone uses PC5/6 and PC8..16. PC7 is not an MMC pin. */
    for (uint32_t pin = 5; pin <= 16; pin++) {
        if (pin == 7) continue;
        AhvEmmcBoardResult result = pin_field(io, state, pin, PC_CFG0, 8, 4, 3);
        if (result != AHV_EMMC_BOARD_OK) return result;
        result = pin_field(io, state, pin, PC_PULL0, 16, 2, 1);
        if (result != AHV_EMMC_BOARD_OK) return result;
        result = pin_field(io, state, pin, PC_DRV0, 16, 2, 2);
        if (result != AHV_EMMC_BOARD_OK) return result;
    }
    return AHV_EMMC_BOARD_OK;
}

static AhvEmmcBoardResult update_clock(AhvEmmcBoardIo *io,
                                        AhvEmmcBoardState *state)
{
    uint32_t address = AHV_EMMC_BOARD_MMC2_BASE + MMC_CMD;
    io->write32(io->context, address, MMC_UPDATE_CLOCK);
    for (uint32_t poll = 0; poll < io->max_update_polls; poll++) {
        if (!(reg_read(io, state, address) & MMC_CMD_START)) {
            uint32_t pending = reg_read(io, state,
                              AHV_EMMC_BOARD_MMC2_BASE + MMC_RINT);
            io->write32(io->context,
                        AHV_EMMC_BOARD_MMC2_BASE + MMC_RINT, pending);
            return AHV_EMMC_BOARD_OK;
        }
        io->delay_us(io->context, 10);
    }
    return AHV_EMMC_BOARD_TIMEOUT;
}

AhvEmmcBoardResult ahv_emmc_board_prepare(AhvEmmcBoardState *state,
                                           AhvEmmcBoardIo io)
{
    if (!state) return AHV_EMMC_BOARD_BAD_ARGUMENT;
    state->stage = AHV_EMMC_BOARD_STAGE_NONE;
    state->last_address = 0;
    state->last_value = 0;
    state->data_clock_hz = 0;
    state->prepared = 0;
    state->sample_delay_programmed = 0;
    if (!io.read32 || !io.write32 || !io.delay_us || !io.power_ready ||
        !io.exclusive_owner || !io.max_update_polls ||
        io.max_update_polls > 200000u)
        return AHV_EMMC_BOARD_BAD_ARGUMENT;

    state->stage = AHV_EMMC_BOARD_STAGE_POWER;
    if (!io.power_ready(io.context)) return AHV_EMMC_BOARD_NOT_READY;

    state->stage = AHV_EMMC_BOARD_STAGE_PINS;
    AhvEmmcBoardResult result = prepare_pins(&io, state);
    if (result != AHV_EMMC_BOARD_OK) return result;

    state->stage = AHV_EMMC_BOARD_STAGE_BUS;
    uint32_t address = AHV_EMMC_BOARD_CCU_BASE + CCU_AHB_GATE0;
    uint32_t value = reg_read(&io, state, address) | MMC2_BUS_BIT;
    result = write_checked(&io, state, address, value, MMC2_BUS_BIT);
    if (result != AHV_EMMC_BOARD_OK) return result;
    address = AHV_EMMC_BOARD_CCU_BASE + CCU_AHB_RESET0;
    value = reg_read(&io, state, address) | MMC2_BUS_BIT;
    result = write_checked(&io, state, address, value, MMC2_BUS_BIT);
    if (result != AHV_EMMC_BOARD_OK) return result;

    /* A64 MMC2 is permanently in new timing mode. Its NTSR mode bit is
     * write-ignored on real hardware, so its readback is not a readiness
     * check. Keep the harmless programming write used by Linux/U-Boot. */
    address = AHV_EMMC_BOARD_MMC2_BASE + MMC_NTSR;
    value = reg_read(&io, state, address) | (1u << 31);
    io.write32(io.context, address, value);
    address = AHV_EMMC_BOARD_CCU_BASE + CCU_MMC2_CLK;
    result = write_checked(&io, state, address, MMC_MODULE_24MHZ,
                           MMC_MODULE_FIELDS);
    if (result != AHV_EMMC_BOARD_OK) return result;

    state->stage = AHV_EMMC_BOARD_STAGE_HOST_RESET;
    io.write32(io.context, AHV_EMMC_BOARD_MMC2_BASE + MMC_GCTRL,
               MMC_RESET_BITS);
    io.delay_us(io.context, 1000);
    /* A64 SOFT_RST/FIFO_RST auto-clear; Linux also waits for DMA_RST.
     * Bound the completion check to 25,000 observations spaced 10 us,
     * matching Linux's 250 ms reset budget without requiring a clock API. */
    uint32_t poll;
    for (poll = 0; poll < MMC_RESET_POLL_LIMIT; poll++) {
        if (!(reg_read(&io, state, AHV_EMMC_BOARD_MMC2_BASE + MMC_GCTRL) &
              MMC_RESET_BITS)) break;
        io.delay_us(io.context, 10);
    }
    if (poll == MMC_RESET_POLL_LIMIT) return AHV_EMMC_BOARD_TIMEOUT;

    state->stage = AHV_EMMC_BOARD_STAGE_CLOCK_OFF;
    address = AHV_EMMC_BOARD_MMC2_BASE + MMC_CLKCR;
    value = reg_read(&io, state, address) & ~MMC_CLK_ENABLE;
    result = write_checked(&io, state, address, value, MMC_CLK_ENABLE);
    if (result != AHV_EMMC_BOARD_OK) return result;
    result = update_clock(&io, state);
    if (result != AHV_EMMC_BOARD_OK) return result;

    state->stage = AHV_EMMC_BOARD_STAGE_MODULE_CLOCK;
    address = AHV_EMMC_BOARD_CCU_BASE + CCU_MMC2_CLK;
    result = write_checked(&io, state, address, MMC_MODULE_400KHZ,
                           MMC_MODULE_FIELDS);
    if (result != AHV_EMMC_BOARD_OK) return result;
    /* A64's sampled-clock delay at identification speed, following the
     * pinned A64 host setup. This does not enter high-speed/DDR mode. */
    io.write32(io.context, AHV_EMMC_BOARD_MMC2_BASE + MMC_SAMP_DL, 1u << 7);
    state->sample_delay_programmed = 1;

    state->stage = AHV_EMMC_BOARD_STAGE_CLOCK_ON;
    address = AHV_EMMC_BOARD_MMC2_BASE + MMC_CLKCR;
    value = (reg_read(&io, state, address) & ~255u) | MMC_CLK_ENABLE;
    result = write_checked(&io, state, address, value,
                           MMC_CLK_ENABLE | 255u);
    if (result != AHV_EMMC_BOARD_OK) return result;
    result = update_clock(&io, state);
    if (result != AHV_EMMC_BOARD_OK) return result;

    state->stage = AHV_EMMC_BOARD_STAGE_WIDTH;
    result = write_checked(&io, state, AHV_EMMC_BOARD_MMC2_BASE + MMC_WIDTH,
                           0, 3u);
    if (result != AHV_EMMC_BOARD_OK) return result;
    state->stage = AHV_EMMC_BOARD_STAGE_READY;
    state->prepared = 1;
    state->data_clock_hz = 400000u;
    return AHV_EMMC_BOARD_OK;
}

AhvEmmcBoardResult ahv_emmc_board_set_data_clock(AhvEmmcBoardState *state,
                                                  AhvEmmcBoardIo io,
                                                  uint32_t hz)
{
    if (!state || !state->prepared || !io.exclusive_owner ||
        !io.read32 || !io.write32 || !io.delay_us ||
        !io.max_update_polls || io.max_update_polls > 200000u ||
        (hz != 24000000u && hz != 400000u))
        return AHV_EMMC_BOARD_BAD_ARGUMENT;
    if (state->data_clock_hz == hz) return AHV_EMMC_BOARD_OK;

    /* A64 MMC2 stays in new timing mode even when the NTSR bit reads zero.
     * U-Boot uses the OSC24M parent directly at <=24 MHz and calibrates the
     * sample delay with SAMP_DL[7].  No PLL or card-mode change is needed. */
    /* The A64/QEMU sample-delay register is not reliably readable. Its
     * programming in board_prepare is the verifiable precondition here. */
    if (!state->sample_delay_programmed) return AHV_EMMC_BOARD_VERIFY_FAILED;

    /* A partial switch must never appear to have retained its old rate. */
    state->data_clock_hz = 0;
    uint32_t address = AHV_EMMC_BOARD_MMC2_BASE + MMC_CLKCR;
    uint32_t clock = reg_read(&io, state, address);
    AhvEmmcBoardResult result = write_checked(&io, state, address,
                                               clock & ~MMC_CLK_ENABLE,
                                               MMC_CLK_ENABLE);
    if (result != AHV_EMMC_BOARD_OK) return result;
    result = update_clock(&io, state);
    if (result != AHV_EMMC_BOARD_OK) return result;

    result = write_checked(&io, state,
                           AHV_EMMC_BOARD_CCU_BASE + CCU_MMC2_CLK,
                           hz == 24000000u ? MMC_MODULE_24MHZ :
                                             MMC_MODULE_400KHZ,
                           MMC_MODULE_FIELDS);
    if (result != AHV_EMMC_BOARD_OK) return result;

    /* CLKCR's internal divider remains zero, matching the known-good
     * identification path and U-Boot's one-bit legacy-speed configuration. */
    clock = (clock & ~255u) | MMC_CLK_ENABLE;
    result = write_checked(&io, state, address, clock,
                           MMC_CLK_ENABLE | 255u);
    if (result != AHV_EMMC_BOARD_OK) return result;
    result = update_clock(&io, state);
    if (result != AHV_EMMC_BOARD_OK) return result;
    state->data_clock_hz = hz;
    return AHV_EMMC_BOARD_OK;
}
