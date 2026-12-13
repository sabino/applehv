/* SPDX-License-Identifier: MIT */
#include "rsb_snapshot.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
enum { BASE = 0x01f03400 };
typedef struct {
    uint32_t regs[13], gate, reset, pins;
    unsigned writes, commands, error, stuck, stopped, reads;
    unsigned native_required, mode_ready, assigned, init_failure, split_data;
    uint32_t receive_data;
    uint64_t ticks;
} Fake;
static uint32_t read32(void *c, uintptr_t a)
{
    Fake *f = c; ++f->reads;
    if (a == 0x01f01428) return f->gate;
    if (a == 0x01f014b0) return f->reset;
    if (a == 0x01f02c00) return f->pins;
    assert(a >= BASE && a <= BASE + 0x30 && !(a & 3));
    if (a == BASE + 0x1c && f->split_data) return f->receive_data;
    return f->regs[(a - BASE) / 4];
}
static void write32(void *c, uintptr_t a, uint32_t v)
{
    Fake *f = c; ++f->writes;
    /* Never writes a clock, reset, mux, charger, regulator or storage field. */
    assert(a == BASE || a == BASE + 4 || a == BASE + 0x28 ||
           a == BASE + 0xc || a == BASE + 0x10 ||
           a == BASE + 0x1c || a == BASE + 0x2c || a == BASE + 0x30);
    if (a == BASE + 0xc) { f->regs[3] &= ~v; return; }
    f->regs[(a - BASE) / 4] = v;
    if (a == BASE && v == 1) {
        assert(f->native_required);
        f->regs[0] = f->init_failure == 1 ? 1 : 0;
        f->mode_ready = f->assigned = 0;
    }
    if (a == BASE + 4) assert(f->native_required && v == 0x103);
    if (a == BASE + 0x28) {
        assert(f->native_required && v == 0x807c3e00);
        f->regs[0x28/4] &= ~0x80000000u;
        f->mode_ready = f->init_failure != 2;
        f->regs[3] = f->mode_ready ? 1 : 2;
    }
    if (a == BASE && (v & 0x80)) {
        if (f->regs[0x2c/4] == 0xe8) {
            assert(f->native_required && f->mode_ready);
            assert(f->regs[0x30/4] == 0x2d03a3);
            f->assigned = f->init_failure != 3;
            f->regs[0] &= ~0x80u;
            f->regs[3] = f->assigned ? 1 : 2;
            return;
        }
        assert(f->regs[0x2c/4] == 0x8b); /* only an RD8 is ever executed */
        assert(f->regs[0x30/4] == 0x2d0000); ++f->commands;
        if (f->stuck) return;
        f->regs[0] &= ~0x80u;
        f->regs[3] = f->error || (f->native_required && !f->assigned) ? 2 : 1;
        f->regs[0x1c/4] = f->regs[0x10/4] ^ 0x5a;
        f->receive_data = f->regs[0x1c/4];
    }
}
static uint64_t ticks(void *c)
{ Fake *f = c; if (!f->stopped) f->ticks += 24000; return f->ticks; }
static void init(Fake *f)
{
    memset(f, 0, sizeof(*f)); f->gate = f->reset = 9; f->pins = 0x77660022;
    f->regs[0] = 0x22; f->regs[0x10/4] = 0xaa; f->regs[0x1c/4] = 0xbb;
    f->regs[0x2c/4] = 0x4e; f->regs[0x30/4] = 0x2d03a3;
}
int main(void)
{
    Fake f; AhvSnapshotIO io = {&f, read32, write32, ticks};
    AhvSnapshotRSB p = {0}; init(&f); uint32_t before[13];
    memcpy(before, f.regs, sizeof(before));
    assert(ahv_snapshot_rsb_begin(&p, &io));
    for (unsigned n = 0; n < 256; ++n) {
        uint8_t value = 0; assert(ahv_snapshot_rsb_read(&p, (uint8_t)n, &value));
        assert(value == (uint8_t)(n ^ 0x5a));
    }
    assert(ahv_snapshot_rsb_end(&p) && !p.active && f.commands == 256);
    assert(!memcmp(before, f.regs, sizeof(before)));
    /* Real Tow-Boot leaves undefined reset bit 0 clear: only RSB bit 3
     * is required. PIO's separate gate remains required. */
    init(&f); f.reset = 8; p = (AhvSnapshotRSB){0};
    assert(ahv_snapshot_rsb_begin(&p, &io) && !f.writes);
    uint8_t sample = 0;
    assert(ahv_snapshot_rsb_read(&p, 0x28, &sample) && sample == (0x28 ^ 0x5a));
    assert(ahv_snapshot_rsb_end(&p) && f.reset == 8 && f.gate == 9);
    for (unsigned n = 0; n < 4; ++n) {
        init(&f); p = (AhvSnapshotRSB){0};
        if (n == 0) f.gate &= ~8u;
        if (n == 1) f.reset &= ~8u;
        if (n == 2) f.pins ^= 1;
        if (n == 3) f.regs[0] |= 0x80;
        assert(!ahv_snapshot_rsb_begin(&p, &io) && !f.writes && !p.active);
    }
    init(&f); p = (AhvSnapshotRSB){0}; f.error = 1;
    assert(ahv_snapshot_rsb_begin(&p, &io)); uint8_t value = 0xcc;
    assert(!ahv_snapshot_rsb_read(&p, 0x28, &value) && value == 0xcc);
    assert(ahv_snapshot_rsb_end(&p));
    for (unsigned n = 0; n < 2; ++n) {
        init(&f); p = (AhvSnapshotRSB){0}; f.stuck = 1; f.stopped = n;
        assert(ahv_snapshot_rsb_begin(&p, &io));
        assert(!ahv_snapshot_rsb_read(&p, 0x28, &value));
        assert(f.reads < 100050 && !ahv_snapshot_rsb_end(&p) && p.active);
    }
    /* Model firmware handing over a controller while the PMIC no longer
     * accepts RSB. Native mode selection AND runtime assignment are needed. */
    init(&f); f.reset = 8; f.native_required = 1; p = (AhvSnapshotRSB){0};
    assert(ahv_snapshot_rsb_begin(&p, &io));
    assert(!ahv_snapshot_rsb_read(&p, 0x28, &sample));
    assert(ahv_snapshot_rsb_end(&p));
    assert(ahv_snapshot_rsb_native_init(&io));
    assert(f.mode_ready && f.assigned && f.reset == 8 && f.gate == 9 &&
           f.pins == 0x77660022);
    assert(ahv_snapshot_rsb_begin(&p, &io));
    assert(ahv_snapshot_rsb_read(&p, 0x28, &sample) && sample == (0x28 ^ 0x5a));
    assert(ahv_snapshot_rsb_end(&p));
    for (unsigned n = 1; n <= 3; ++n) {
        init(&f); f.native_required = 1; f.init_failure = n;
        assert(!ahv_snapshot_rsb_native_init(&io));
        assert(f.reads < 1000 && !f.commands);
    }
    init(&f); f.native_required = 1; f.regs[0] |= 0x80;
    assert(!ahv_snapshot_rsb_native_init(&io) && !f.writes);
    init(&f); f.native_required = 1; f.pins ^= 1;
    assert(!ahv_snapshot_rsb_native_init(&io) && !f.writes);
    /* Real DATA reads retain the last receive byte despite a transmit-buffer
     * write. That observation is evidence, not a configuration failure. */
    init(&f); f.split_data = 1; f.receive_data = 0xbb;
    p = (AhvSnapshotRSB){0};
    assert(ahv_snapshot_rsb_begin(&p, &io));
    assert(ahv_snapshot_rsb_read(&p, 0x28, &sample));
    assert(ahv_snapshot_rsb_end(&p) && !p.active);
    assert(f.receive_data == (0x28 ^ 0x5a) && f.regs[0x1c/4] == 0xbb);
    puts("RSB_SNAPSHOT_SYNTHETIC_PASS"); return 0;
}
