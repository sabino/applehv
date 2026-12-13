/* SPDX-License-Identifier: MIT */
/* Original polled A64 TWI0 register read for the PinePhone touch gate.
 * Register semantics: Allwinner A64 User Manual v1.1, section 7.1.5.
 */
#include "twi0_probe.h"

enum {
    DATA = 0x08, CONTROL = 0x0c, STATUS = 0x10,
    CLOCK = 0x14, RESET = 0x18, LINE = 0x20,
    ACK = 4, INT_FLAG = 8, STOP = 16, START = 32, BUS = 64,
    ST_START = 0x08, ST_RESTART = 0x10, ST_ADDR_WRITE = 0x18,
    ST_DATA_WRITE = 0x28, ST_ADDR_READ = 0x40,
    ST_DATA_ACK = 0x50, ST_DATA_NACK = 0x58, ST_IDLE = 0xf8,
    MAX_LENGTH = 16, WAIT_LIMIT = 100000,
};

static uint32_t get(const AhvTwi0ProbeIO *io, uint32_t offset)
{
    return io->read(io->context, offset);
}

static void put(const AhvTwi0ProbeIO *io, uint32_t offset, uint32_t value)
{
    io->write(io->context, offset, value);
}

static int wait_for_flag(const AhvTwi0ProbeIO *io, uint8_t expected,
                         uint32_t stage, AhvTwi0ProbeResult *result)
{
    uint64_t deadline = io->counter(io->context) + io->stage_timeout_ticks;
    for (uint32_t i = 0; i < WAIT_LIMIT; ++i) {
        uint32_t control = get(io, CONTROL);
        if (control & INT_FLAG) {
            uint32_t status = get(io, STATUS) & 0xffu;
            result->stage = stage;
            result->status = status;
            result->control = control;
            return status == expected ? 0 : -2;
        }
        if (io->counter(io->context) >= deadline) {
            break;
        }
    }
    result->stage = stage;
    result->status = get(io, STATUS) & 0xffu;
    result->control = get(io, CONTROL);
    return -1;
}

static void delay_line(const AhvTwi0ProbeIO *io)
{
    uint64_t deadline = io->counter(io->context) + 120u; /* 5 us at 24 MHz */
    for (uint32_t i = 0; i < 1000u && io->counter(io->context) < deadline;
         ++i) {
    }
}

static void recover(const AhvTwi0ProbeIO *io, AhvTwi0ProbeResult *result)
{
    put(io, RESET, 1);
    uint64_t deadline = io->counter(io->context) + io->stage_timeout_ticks;
    for (uint32_t i = 0; i < WAIT_LIMIT && (get(io, RESET) & 1u); ++i) {
        if (io->counter(io->context) >= deadline) {
            break;
        }
    }
    uint32_t line = get(io, LINE);
    /* Only clock a stuck SDA if SCL itself is high. Never drive SDA. */
    if ((line & 0x30u) == 0x20u) {
        for (uint32_t i = 0; i < 9u; ++i) {
            put(io, LINE, 0x06u); /* SCL manual low, SDA untouched */
            delay_line(io);
            put(io, LINE, 0x0eu); /* SCL manual high */
            delay_line(io);
            result->recovery_pulses++;
            if (get(io, LINE) & 0x10u) {
                break;
            }
        }
    }
    put(io, LINE, 0x0au); /* release SCL, leave SDA control disabled */
    result->line_control = get(io, LINE);
}

static int send_stop(const AhvTwi0ProbeIO *io, AhvTwi0ProbeResult *result)
{
    put(io, CONTROL, BUS | STOP | INT_FLAG);
    uint64_t deadline = io->counter(io->context) + io->stage_timeout_ticks;
    for (uint32_t i = 0; i < WAIT_LIMIT; ++i) {
        uint32_t control = get(io, CONTROL);
        uint32_t status = get(io, STATUS) & 0xffu;
        if (!(control & STOP) && status == ST_IDLE) {
            return 0;
        }
        if (io->counter(io->context) >= deadline) {
            break;
        }
    }
    result->stage = 9;
    result->status = get(io, STATUS) & 0xffu;
    result->control = get(io, CONTROL);
    return -1;
}

int ahv_twi0_probe_read(const AhvTwi0ProbeIO *io, uint8_t address,
                        uint16_t register_address, uint8_t *data,
                        uint32_t length, AhvTwi0ProbeResult *result)
{
    if (!io || !io->read || !io->write || !io->counter ||
        !result || !data || !length || length > MAX_LENGTH ||
        address > 0x7fu || !io->stage_timeout_ticks) {
        return -3;
    }
    result->stage = 0;
    result->status = 0;
    result->control = 0;
    result->line_control = 0;
    result->recovery_pulses = 0;
    /* 24 MHz APB2 / (10 * (5+1)) = 400 kHz. No interrupt is enabled. */
    put(io, CLOCK, 5u << 3);
    put(io, CONTROL, BUS);
    put(io, CONTROL, BUS | START);
    int status = wait_for_flag(io, ST_START, 1, result);
    if (status) goto fail;

    put(io, DATA, (uint32_t)address << 1);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_ADDR_WRITE, 2, result);
    if (status) goto fail;

    put(io, DATA, register_address >> 8);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_DATA_WRITE, 3, result);
    if (status) goto fail;

    put(io, DATA, register_address & 0xffu);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_DATA_WRITE, 4, result);
    if (status) goto fail;

    put(io, CONTROL, BUS | START);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_RESTART, 5, result);
    if (status) goto fail;

    put(io, DATA, ((uint32_t)address << 1) | 1u);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_ADDR_READ, 6, result);
    if (status) goto fail;

    for (uint32_t i = 0; i < length; ++i) {
        put(io, CONTROL, BUS | INT_FLAG | (i + 1u < length ? ACK : 0u));
        status = wait_for_flag(io, i + 1u < length ? ST_DATA_ACK :
                               ST_DATA_NACK, 7, result);
        if (status) goto fail;
        data[i] = get(io, DATA) & 0xffu;
    }
    if (send_stop(io, result) == 0) {
        result->stage = 8;
        result->status = ST_IDLE;
        result->control = get(io, CONTROL);
        result->line_control = get(io, LINE);
        return 0;
    }
    recover(io, result);
    return -1;

fail:
    if (send_stop(io, result) != 0 || status == -1) {
        recover(io, result);
    }
    return status;
}

int ahv_twi0_gt917s_clear(const AhvTwi0ProbeIO *io,
                           AhvTwi0ProbeResult *result)
{
    if (!io || !io->read || !io->write || !io->counter || !result ||
        !io->stage_timeout_ticks) return -3;
    result->stage = result->status = result->control = 0;
    result->line_control = result->recovery_pulses = 0;
    put(io, CLOCK, 5u << 3);
    put(io, CONTROL, BUS);
    put(io, CONTROL, BUS | START);
    int status = wait_for_flag(io, ST_START, 1, result);
    if (status) goto fail;
    put(io, DATA, 0x5du << 1);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_ADDR_WRITE, 2, result);
    if (status) goto fail;
    put(io, DATA, 0x81u);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_DATA_WRITE, 3, result);
    if (status) goto fail;
    put(io, DATA, 0x4eu);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_DATA_WRITE, 4, result);
    if (status) goto fail;
    put(io, DATA, 0u);
    put(io, CONTROL, BUS | INT_FLAG);
    status = wait_for_flag(io, ST_DATA_WRITE, 5, result);
    if (status) goto fail;
    if (send_stop(io, result) == 0) {
        result->stage = 8;
        result->status = ST_IDLE;
        result->control = get(io, CONTROL);
        result->line_control = get(io, LINE);
        return 0;
    }
    recover(io, result);
    return -1;
fail:
    if (send_stop(io, result) != 0 || status == -1) recover(io, result);
    return status;
}
