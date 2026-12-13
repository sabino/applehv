/* SPDX-License-Identifier: MIT
 * Original bounded reader. Register provenance: Linux v6.12 sunxi-rsb.c
 * and pinctrl-sun50i-a64-r.c; A64 R_PRCM gate/reset from the existing port.
 */
#include "rsb_snapshot.h"
#include <stddef.h>
enum { RSB = 0x01f03400, GATE = 0x01f01428, RESET = 0x01f014b0,
       PINS = 0x01f02c00 };
static uint32_t read_reg(AhvSnapshotRSB *p, unsigned off)
{ return p->io.read(p->io.context, RSB + off); }
static void write_reg(AhvSnapshotRSB *p, unsigned off, uint32_t value)
{ p->io.write(p->io.context, RSB + off, value); }
static int bus_ready(const AhvSnapshotIO *io)
{
    return io && io->read && io->write && io->counter &&
        (io->read(io->context, GATE) & 9u) == 9u &&
        (io->read(io->context, RESET) & 8u) == 8u &&
        (io->read(io->context, PINS) & 0xffu) == 0x22u;
}
static int wait_clear(AhvSnapshotRSB *p, unsigned off, uint32_t mask,
                      uint64_t limit)
{
    uint64_t start = p->io.counter(p->io.context);
    for (unsigned n = 0; n < 1000000; ++n) {
        if (!(read_reg(p, off) & mask)) return 1;
        if (p->io.counter(p->io.context) - start >= limit) return 0;
    }
    return 0;
}
int ahv_snapshot_rsb_native_init(const AhvSnapshotIO *io)
{
    if (!bus_ready(io)) return 0;
    AhvSnapshotRSB p = {.io = *io};
    if (read_reg(&p, 0) & 0xc1u) return 0;
    /* Same transport sequence as the working native a64_rsb_init:
     * controller reset, 3 MHz, PMIC RSB mode, 0x3a3 -> runtime 0x2d.
     * Raw clock/GPIO state is already captured; no power setting changes. */
    write_reg(&p, 0, 1u);
    if (!wait_clear(&p, 0, 1u, 2400000u)) return 0;
    write_reg(&p, 4, 0x0103u);
    write_reg(&p, 0x28, 0x807c3e00u);
    if (!wait_clear(&p, 0x28, 0x80000000u, 2400000u)) return 0;
    uint32_t status = read_reg(&p, 0x0c);
    write_reg(&p, 0x0c, status);
    if ((status & 7u) != 1u) return 0;
    write_reg(&p, 0x30, 0x002d03a3u);
    write_reg(&p, 0x2c, 0xe8u);
    write_reg(&p, 0, 0x80u);
    if (!wait_clear(&p, 0, 0x80u, 120000u)) return 0;
    status = read_reg(&p, 0x0c);
    write_reg(&p, 0x0c, status);
    return (status & 7u) == 1u;
}
int ahv_snapshot_rsb_begin(AhvSnapshotRSB *p, const AhvSnapshotIO *io)
{
    if (!p || p->active || !io || !io->read || !io->write || !io->counter)
        return 0;
    /* Gate bit 0 is PIO and bit 3 is RSB. Only bit 3 has an RSB
     * reset line; reset bit 0 is undefined in the A64 R-CCU table. */
    if (!bus_ready(io))
        return 0;
    p->io = *io;
    p->ctrl = read_reg(p, 0);
    if (p->ctrl & 0xc1u) return 0;
    p->addr = read_reg(p, 0x10); p->data = read_reg(p, 0x1c);
    p->command = read_reg(p, 0x2c); p->device = read_reg(p, 0x30);
    p->active = 1;
    return 1;
}
int ahv_snapshot_rsb_read(AhvSnapshotRSB *p, uint8_t reg, uint8_t *value)
{
    if (!p || !p->active || !value || (read_reg(p, 0) & 0xc1u)) return 0;
    write_reg(p, 0x0c, read_reg(p, 0x0c) & 7u); /* observed W1C status */
    write_reg(p, 0x2c, 0x8bu); /* RD8 only, never WR8 */
    write_reg(p, 0x30, 0x002d0000u); write_reg(p, 0x10, reg);
    write_reg(p, 0, (p->ctrl & ~0xc3u) | 0x80u);
    uint64_t start = p->io.counter(p->io.context);
    unsigned n;
    for (n = 0; n < 100000; ++n) {
        if (!(read_reg(p, 0) & 0x80u)) break;
        if (p->io.counter(p->io.context) - start >= 120000u) return 0;
    }
    if (n == 100000) return 0;
    uint32_t status = read_reg(p, 0x0c) & 7u;
    write_reg(p, 0x0c, status);
    if (status != 1u) return 0;
    *value = (uint8_t)read_reg(p, 0x1c);
    return 1;
}
int ahv_snapshot_rsb_end(AhvSnapshotRSB *p)
{
    if (!p || !p->active || (read_reg(p, 0) & 0xc1u)) return 0;
    write_reg(p, 0x10, p->addr); write_reg(p, 0x1c, p->data);
    write_reg(p, 0x2c, p->command); write_reg(p, 0x30, p->device);
    write_reg(p, 0, p->ctrl);
    /* DATA reads the latest receive byte on the real controller. Writing
     * its transmit buffer cannot restore that receive observation. Restore
     * the idle configuration, and retain before/after DATA in UART evidence. */
    if (read_reg(p, 0x10) != p->addr ||
        read_reg(p, 0x2c) != p->command || read_reg(p, 0x30) != p->device ||
        read_reg(p, 0) != p->ctrl) return 0;
    p->active = 0;
    return 1;
}
