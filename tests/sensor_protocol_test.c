/* SPDX-License-Identifier: MIT */
/* Original in-memory devices, not a PinePhone or Apple driver execution. */
#include "mpu6050.h"
#include "stk33xx.h"
#include "vibrator.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t mpu[128], stk[128];
    uint32_t reads, writes, fail_read, fail_write, fail_write2;
    uint32_t applied_failure, change_read;
    uint64_t ticks, read_ticks, write_ticks;
} Model;

static int read_bus(void *context, uint8_t addr, uint8_t reg,
                    uint8_t *out, uint32_t n)
{
    Model *m = context;
    assert(addr == 0x68 || addr == 0x48);
    assert(n && n <= 16 && reg + n <= 128);
    uint8_t *space = addr == 0x68 ? m->mpu : m->stk;
    m->reads++; m->ticks += m->read_ticks;
    if (m->reads == m->fail_read) { out[0] = 0xba; return -73; }
    if (m->reads == m->change_read) space[reg] ^= 8;
    memcpy(out, space + reg, n);
    return 0;
}

static int write_bus(void *context, uint8_t addr, uint8_t reg,
                     const uint8_t *in, uint32_t n)
{
    Model *m = context;
    assert(addr == 0x68 && n == 1);
    assert(reg == 0x6b || reg == 0x6c || reg == 0x1c);
    m->writes++; m->ticks += m->write_ticks;
    int failed = m->writes == m->fail_write || m->writes == m->fail_write2;
    if (!failed || m->writes == m->applied_failure) m->mpu[reg] = *in;
    return failed ? -73 : 0;
}

static uint64_t bus_counter(void *context)
{ return ((Model *)context)->ticks; }

static AhvSensorBus bus(Model *m)
{
    AhvSensorBus result = {m, read_bus, write_bus, bus_counter};
    return result;
}

static int start_mpu(AhvSensorBus *io, AhvMpu6050Session *s,
                       uint64_t now, uint64_t ticks_per_ms)
{
    ((Model *)io->context)->ticks = now;
    return ahv_mpu6050_start(io, s, ticks_per_ms);
}

static int sample_mpu(AhvSensorBus *io, const AhvMpu6050Session *s,
                        uint64_t now, AhvAcceleration *value)
{
    ((Model *)io->context)->ticks = now;
    return ahv_mpu6050_sample(io, s, value);
}

static Model model(void)
{
    Model m = {0};
    m.mpu[0x75] = 0x68;
    m.mpu[0x6b] = 0x69;
    m.mpu[0x6c] = 0x3f;
    m.mpu[0x1c] = 0x1a;
    m.mpu[0x3a] = 1;
    /* +1 g X, -1 g Y, most-negative signed Z in a big-endian burst. */
    m.mpu[0x3b] = 0x40;
    m.mpu[0x3d] = 0xc0;
    m.mpu[0x3f] = 0x80;
    m.stk[0x3e] = 0x51;
    m.stk[0] = 3;
    m.stk[1] = 0x26;
    m.stk[2] = 0x35;
    m.stk[0x10] = 0xc1;
    m.stk[0x11] = 0x12;
    m.stk[0x12] = 0x34;
    m.stk[0x13] = 0xab;
    m.stk[0x14] = 0xcd;
    return m;
}

static void acceleration_cases(void)
{
    Model m = model();
    AhvSensorBus io = bus(&m);
    AhvMpu6050Snapshot snapshot = {0};
    assert(ahv_mpu6050_probe(&io, &snapshot) == 0);
    assert(snapshot.identity == 0x68 && snapshot.power1 == 0x69);
    assert(!m.writes);
    AhvMpu6050Session s = {0};
    assert(start_mpu(&io, &s, 100, 24) == 0);
    assert(m.mpu[0x6b] == 9 && m.mpu[0x6c] == 7 && m.mpu[0x1c] == 2);
    assert(s.restore_mask == 7 && s.active);
    assert(start_mpu(&io, &s, 100, 24) == AHV_SENSOR_CONFLICT);
    AhvAcceleration value = {7, 8, 9, 10}, before = value;
    assert(sample_mpu(&io, &s, 579, &value) == AHV_SENSOR_NOT_READY);
    assert(value.x == before.x && value.timestamp_ticks == before.timestamp_ticks);
    assert(sample_mpu(&io, &s, 580, &value) == 0);
    assert(value.x == 65536 && value.y == -65536 && value.z == -131072);
    assert(value.timestamp_ticks == 580);
    const int8_t mount[9] = {0,-1,0, 1,0,0, 0,0,1};
    assert(ahv_acceleration_map(&value, mount, &value) == 0);
    assert(value.x == 65536 && value.y == 65536 && value.z == -131072);
    int8_t bad[9] = {1,0,0, 1,0,0, 0,0,1};
    assert(ahv_acceleration_map(&value, bad, &value) == AHV_SENSOR_INVALID);
    value.y = INT32_MIN;
    assert(ahv_acceleration_map(&value, mount, &value) == AHV_SENSOR_INVALID);
    /* Restore owned fields while preserving an unrelated temperature bit. */
    m.mpu[0x6b] ^= 8;
    assert(ahv_mpu6050_stop(&io, &s) == 0);
    assert(m.mpu[0x6b] == 0x61 && m.mpu[0x6c] == 0x3f && m.mpu[0x1c] == 0x1a);
    assert(!s.active && !s.restore_mask);

    m = model(); io = bus(&m); s = (AhvMpu6050Session){0};
    m.mpu[0x75] = 0x70;
    assert(start_mpu(&io, &s, 0, 24) == AHV_SENSOR_ID && !m.writes);
    m.mpu[0x75] = 0x68; m.mpu[0x1c] |= 0x80;
    assert(start_mpu(&io, &s, 0, 24) == AHV_SENSOR_CONFLICT && !m.writes);
    m = model(); io = bus(&m); s = (AhvMpu6050Session){0};
    m.fail_write = 1; m.fail_write2 = 2; m.applied_failure = 1;
    assert(start_mpu(&io, &s, 0, 24) == -73);
    assert(!s.active && s.restore_mask == 1 && s.cleanup_error == -73);
    assert(start_mpu(&io, &s, 0, 24) == AHV_SENSOR_CONFLICT);
    assert(ahv_mpu6050_stop(&io, &s) == 0 && !s.restore_mask);
    assert(m.mpu[0x6b] == 0x69);

    /* Fault at every read in preparation: no leaked owned fields. */
    for (uint32_t n = 1; n <= 10; ++n) {
        m = model(); io = bus(&m); s = (AhvMpu6050Session){0}; m.fail_read = n;
        assert(start_mpu(&io, &s, 0, 24) == -73);
        assert(!s.active && !s.restore_mask);
        assert(m.mpu[0x6b] == 0x69 && m.mpu[0x6c] == 0x3f && m.mpu[0x1c] == 0x1a);
    }
    m = model(); io = bus(&m); s = (AhvMpu6050Session){0};
    assert(start_mpu(&io, &s, UINT64_MAX - 200, 24) == 0);
    assert(sample_mpu(&io, &s, 279, &value) == 0);
    m.mpu[0x3a] = 0; before = value;
    assert(sample_mpu(&io, &s, 300, &value) == AHV_SENSOR_NOT_READY);
    assert(value.x == before.x && value.timestamp_ticks == before.timestamp_ticks);
    m.mpu[0x3a] = 1;
    m.fail_read = m.reads + 5;
    assert(sample_mpu(&io, &s, 301, &value) == -73);
    assert(value.x == before.x && value.timestamp_ticks == before.timestamp_ticks);
    m.fail_read = 0; m.change_read = m.reads + 6;
    assert(sample_mpu(&io, &s, 302, &value) == AHV_SENSOR_CONFLICT);
    assert(value.x == before.x && value.timestamp_ticks == before.timestamp_ticks);
    /* Bus time is included in startup and timestamping, not subtracted. */
    Model delayed = model(); delayed.read_ticks = 1; delayed.write_ticks = 100;
    AhvSensorBus delayed_io = bus(&delayed); AhvMpu6050Session delayed_s = {0};
    assert(start_mpu(&delayed_io, &delayed_s, 100, 24) == 0);
    assert(delayed_s.started_ticks > 400);
    assert(sample_mpu(&delayed_io, &delayed_s, 580, &value) == AHV_SENSOR_NOT_READY);
    assert(sample_mpu(&delayed_io, &delayed_s, delayed_s.started_ticks + 480, &value) == 0);
    assert(value.timestamp_ticks == delayed.ticks);
    /* Another owner changes the range: stop fails visibly and does not
     * overwrite its value; other restore fields still complete. */
    m.mpu[0x1c] = 8;
    assert(ahv_mpu6050_stop(&io, &s) == AHV_SENSOR_CONFLICT);
    assert(s.restore_mask == 4 && m.mpu[0x1c] == 8);
}

static void light_cases(void)
{
    Model m = model(); AhvSensorBus io = bus(&m);
    AhvStk33xxSample s = {0};
    assert(ahv_stk33xx_read(&io, &s) == 0);
    assert(s.identity == 0x51 && s.enabled_channels == 3);
    assert(s.ambient_counts == 0xabcd && s.proximity_counts == 0x1234);
    assert(s.ambient_gain == 3 && s.ambient_integration == 5);
    assert(s.proximity_gain == 2 && s.proximity_integration == 6 && !m.writes);
    m.stk[0] = 1;
    assert(ahv_stk33xx_read(&io, &s) == 0 && s.enabled_channels == 1);
    AhvStk33xxSample before = s;
    m.stk[0] = 0;
    assert(ahv_stk33xx_read(&io, &s) == AHV_SENSOR_NOT_READY);
    assert(s.ambient_counts == before.ambient_counts && s.enabled_channels == 1);
    m.stk[0x3e] = 0xff;
    assert(ahv_stk33xx_read(&io, &s) == AHV_SENSOR_ID);
    for (uint32_t n = 1; n <= 4; ++n) {
        m = model(); io = bus(&m); m.fail_read = n;
        assert(ahv_stk33xx_read(&io, &s) == -73);
        assert(s.ambient_counts == before.ambient_counts && s.enabled_channels == 1);
        assert(!m.writes);
    }
}

typedef struct { uint8_t level; uint32_t writes, fail_write; } Motor;
static int motor_read(void *context, uint8_t *level)
{ *level = ((Motor *)context)->level; return 0; }
static int motor_write(void *context, uint8_t level)
{
    Motor *m = context; m->writes++;
    if (m->writes == m->fail_write) return -73;
    m->level = level; return 0;
}
static void vibration_cases(void)
{
    Motor m = {0}; AhvVibratorIO io = {&m, motor_read, motor_write};
    AhvVibratorPulse p = {0};
    assert(ahv_vibrator_start(&io, &p, UINT64_MAX-20, 1, 40) == 0);
    assert(m.level == 1 && p.pending_off);
    assert(ahv_vibrator_start(&io, &p, 0, 1, 1000) == AHV_SENSOR_CONFLICT);
    assert(ahv_vibrator_poll(&io, &p, 18) == AHV_SENSOR_NOT_READY && m.level == 1);
    m.fail_write = 2;
    assert(ahv_vibrator_poll(&io, &p, 19) == -73 && p.pending_off && m.level == 1);
    assert(ahv_vibrator_stop(&io, &p) == 0 && !p.pending_off && m.level == 0);
    assert(ahv_vibrator_start(&io, &p, 0, 1, 1001) == AHV_SENSOR_INVALID);
    assert(ahv_vibrator_start(&io, &p, 0, 0, 1) == AHV_SENSOR_INVALID);
    m.level = 1;
    assert(ahv_vibrator_start(&io, &p, 0, 1, 1) == AHV_SENSOR_CONFLICT);
}

int main(void)
{
    acceleration_cases(); light_cases(); vibration_cases();
    puts("SYNTHETIC_SENSOR_PROTOCOL_PASS");
    return 0;
}
