/* SPDX-License-Identifier: MIT */
#include "twi0_probe.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint32_t control, status, line, phase, rx_index, rx_length;
    uint32_t stop_count, reset_count, low_pulses;
    uint8_t writes[4], write_count, bytes[16];
    uint64_t ticks;
    int stuck;
} Mock;

static uint32_t mock_read(void *context, uint32_t offset)
{
    Mock *m = context;
    if (offset == 0x0c) return m->control;
    if (offset == 0x10) return m->status;
    if (offset == 0x20) return m->line;
    if (offset == 0x18) return 0;
    if (offset == 0x08) return m->bytes[m->rx_index - 1u];
    return 0;
}

static void mock_write(void *context, uint32_t offset, uint32_t value)
{
    Mock *m = context;
    if (offset == 0x08) {
        assert(m->write_count < sizeof(m->writes));
        m->writes[m->write_count++] = value & 0xffu;
    } else if (offset == 0x18) {
        assert(value == 1u);
        m->reset_count++;
    } else if (offset == 0x20) {
        if (value == 0x06) m->low_pulses++;
        if (value == 0x0e && m->low_pulses >= 3u) m->line |= 0x10u;
    } else if (offset == 0x0c) {
        m->control = value & ~8u;
        if (value & 16u) {
            m->stop_count++;
            if (!m->stuck) {
                m->status = 0xf8u;
                m->phase = 0;
                m->control = 64u;
            }
        } else if (value & 32u) {
            if (!m->stuck && m->phase == 0) {
                m->phase = 1;
                m->status = 0x08;
                m->control = 72;
            } else if (!m->stuck && m->phase == 4) {
                m->phase = 5;
            }
        } else if ((value & 8u) && !m->stuck) {
            switch (m->phase) {
            case 1: m->phase = 2; m->status = 0x18; break;
            case 2: m->phase = 3; m->status = 0x28; break;
            case 3: m->phase = 4; m->status = 0x28; break;
            case 4: m->phase = 8; m->status = 0x28; break;
            case 5: m->phase = 6; m->status = 0x10; break;
            case 6: m->phase = 7; m->status = 0x40; break;
            default:
                assert(m->phase == 7);
                m->rx_index++;
                m->status = m->rx_index == m->rx_length ? 0x58 : 0x50;
                break;
            }
            m->control = 72;
        }
    }
}

static uint64_t mock_counter(void *context)
{
    Mock *m = context;
    m->ticks += 1000;
    return m->ticks;
}

int main(void)
{
    Mock m = {.line = 0x3a, .rx_length = 4,
              .bytes = {'9', '1', '7', 'S'}};
    AhvTwi0ProbeIO io = {&m, mock_read, mock_write, mock_counter, 120000};
    AhvTwi0ProbeResult result;
    uint8_t id[4] = {0};
    assert(ahv_twi0_probe_read(&io, 0x5d, 0x8140, id, 4, &result) == 0);
    assert(id[0] == '9' && id[1] == '1' && id[2] == '7' && id[3] == 'S');
    assert(m.write_count == 4 && m.writes[0] == 0xba &&
           m.writes[1] == 0x81 && m.writes[2] == 0x40 &&
           m.writes[3] == 0xbb);
    assert(result.stage == 8 && result.status == 0xf8 &&
           result.recovery_pulses == 0 && m.stop_count == 1);

    m.write_count = 0;
    m.rx_index = 0;
    m.rx_length = 1;
    m.bytes[0] = 0x81;
    uint8_t config = 0;
    assert(ahv_twi0_probe_read(&io, 0x5d, 0x804d, &config, 1, &result) == 0);
    assert(config == 0x81 && m.writes[1] == 0x80 && m.writes[2] == 0x4d);

    m.write_count = 0;
    assert(ahv_twi0_gt917s_clear(&io, &result) == 0);
    assert(m.write_count == 4 && m.writes[0] == 0xbau &&
           m.writes[1] == 0x81u && m.writes[2] == 0x4eu &&
           m.writes[3] == 0u);
    assert(result.stage == 8 && result.status == 0xf8u);

    Mock blocked = {.line = 0x20, .status = 0xf8, .stuck = 1};
    io.context = &blocked;
    assert(ahv_twi0_probe_read(&io, 0x5d, 0x8140, id, 4, &result) == -1);
    assert(blocked.reset_count == 1 && blocked.stop_count == 1 &&
           result.recovery_pulses == 3 && blocked.low_pulses == 3);
    assert(result.line_control & 0x10u);
    puts("twi0_probe_test: PASS");
    return 0;
}
