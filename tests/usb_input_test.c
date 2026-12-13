/* SPDX-License-Identifier: MIT */
#include "usb_input.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    uint8_t regs[256];
    unsigned reads, writes, fail_read, fail_write, apply_failed_write;
    unsigned fail_all_reads, fail_all_writes;
} Fixture;
static int read_reg(void *ctx, uint8_t reg, uint8_t *out)
{
    Fixture *f = ctx;
    assert(reg == 0 || reg == 1 || reg == 0x2c || reg == 0x35);
    ++f->reads;
    if (f->fail_all_reads || f->reads == f->fail_read) return 0;
    *out = f->regs[reg]; return 1;
}
static int write_reg(void *ctx, uint8_t reg, uint8_t value)
{
    Fixture *f = ctx;
    assert(reg == 0x2c || reg == 0x35);
    assert(!((f->regs[reg] ^ value) & (reg == 0x2c ? 0xfeu : 0x0fu)));
    if (reg == 0x35) assert((value >> 4) == 1 || (value >> 4) == 2);
    ++f->writes;
    int failed = f->fail_all_writes || f->writes == f->fail_write;
    if (!failed || f->apply_failed_write) f->regs[reg] = value;
    return !failed;
}
static AhvUsbInputIO init(Fixture *f)
{
    memset(f, 0, sizeof(*f));
    f->regs[0] = 0xfa; f->regs[1] = 0x70;
    f->regs[0x2c] = 0xb1; f->regs[0x35] = 0x1a;
    return (AhvUsbInputIO){f, read_reg, write_reg};
}
static void restored(const Fixture *f, const AhvUsbInput *p)
{
    assert(f->regs[0x35] == 0x1a && f->regs[0x2c] == 0xb1);
    assert(!p->active && !p->restore_pending);
}
int main(void)
{
    Fixture f; AhvUsbInput p = {0}; AhvUsbInputIO io = init(&f);
    assert(ahv_usb_input_begin(&p, &io, 500) == AHV_USB_INPUT_ARGUMENT);
    assert(!f.reads && !f.writes);
    assert(!ahv_usb_input_begin(&p, &io, 900));
    assert(p.active && !p.restore_pending && f.writes == 2);
    assert(f.regs[0x35] == 0x2a && f.regs[0x2c] == 0xb0);
    assert(ahv_usb_input_begin(&p, &io, 900) == AHV_USB_INPUT_ARGUMENT);
    assert(!ahv_usb_input_check(&p));
    assert(!ahv_usb_input_end(&p)); restored(&f, &p);
    unsigned reads = f.reads, writes = f.writes;
    assert(!ahv_usb_input_end(&p) && !ahv_usb_input_check(&p));
    assert(f.reads == reads && f.writes == writes);
    for (unsigned input = 0; input < 4; ++input) {
        io = init(&f); p = (AhvUsbInput){0}; f.regs[0] = (uint8_t)(input << 4);
        int rc = ahv_usb_input_begin(&p, &io, 900);
        if (input == 3) { assert(!rc); assert(!ahv_usb_input_end(&p)); }
        else assert(rc == AHV_USB_INPUT_SOURCE && !f.writes && !p.active);
    }
    for (unsigned mode = 0; mode < 256; ++mode) {
        io = init(&f); p = (AhvUsbInput){0}; f.regs[1] = (uint8_t)mode;
        int rc = ahv_usb_input_begin(&p, &io, 900);
        if ((mode & 0xb0u) == 0x30u) { assert(!rc); assert(!ahv_usb_input_end(&p)); }
        else assert(rc == AHV_USB_INPUT_SOURCE && !f.writes && !p.active);
    }
    for (unsigned limit = 0; limit < 16; ++limit) {
        io = init(&f); p = (AhvUsbInput){0}; f.regs[0x35] = (uint8_t)(limit << 4);
        int rc = ahv_usb_input_begin(&p, &io, 900);
        if (limit == 1) { assert(!rc); assert(!ahv_usb_input_end(&p)); }
        else assert(rc == AHV_USB_INPUT_SOURCE && !f.writes && !p.active);
    }
    /* Fault each apply-time read, including verification after writes. A
     * failed bus write may still have reached the device. */
    for (unsigned fault = 1; fault <= 10; ++fault) {
        io = init(&f); p = (AhvUsbInput){0}; f.fail_read = fault;
        assert(ahv_usb_input_begin(&p, &io, 900) == AHV_USB_INPUT_IO);
        restored(&f, &p);
    }
    for (unsigned apply = 0; apply < 2; ++apply)
        for (unsigned fault = 1; fault <= 2; ++fault) {
            io = init(&f); p = (AhvUsbInput){0};
            f.fail_write = fault; f.apply_failed_write = apply;
            assert(ahv_usb_input_begin(&p, &io, 900) == AHV_USB_INPUT_IO);
            restored(&f, &p);
        }
    io = init(&f); p = (AhvUsbInput){0}; assert(!ahv_usb_input_begin(&p, &io, 900));
    f.regs[0] &= (uint8_t)~0x10u;
    assert(ahv_usb_input_check(&p) == AHV_USB_INPUT_SOURCE); restored(&f, &p);
    io = init(&f); p = (AhvUsbInput){0}; assert(!ahv_usb_input_begin(&p, &io, 900));
    f.regs[0x35] = 0x1a; /* Another actor lowers the limit: never fight it. */
    assert(ahv_usb_input_check(&p) == AHV_USB_INPUT_SOURCE); restored(&f, &p);
    io = init(&f); p = (AhvUsbInput){0}; assert(!ahv_usb_input_begin(&p, &io, 900));
    f.regs[0x35] = 0x25; f.regs[0x2c] = 0xc0; /* Unrelated fields change. */
    assert(!ahv_usb_input_end(&p) && f.regs[0x35] == 0x15 && f.regs[0x2c] == 0xc1);
    io = init(&f); p = (AhvUsbInput){0}; assert(!ahv_usb_input_begin(&p, &io, 900));
    f.fail_all_reads = 1;
    assert(ahv_usb_input_check(&p) == AHV_USB_INPUT_RESTORE && p.active && p.restore_pending);
    f.fail_all_reads = 0; assert(!ahv_usb_input_check(&p)); restored(&f, &p);
    io = init(&f); p = (AhvUsbInput){0}; assert(!ahv_usb_input_begin(&p, &io, 900));
    f.fail_all_writes = 1;
    assert(ahv_usb_input_end(&p) == AHV_USB_INPUT_RESTORE && p.active);
    assert(f.regs[0x2c] == 0xb0); /* Keep BC suspended until current is restored. */
    f.fail_all_writes = 0; assert(!ahv_usb_input_end(&p)); restored(&f, &p);
    assert(ahv_usb_input_begin(NULL, &io, 900) == AHV_USB_INPUT_ARGUMENT);
    assert(ahv_usb_input_check(NULL) == AHV_USB_INPUT_ARGUMENT);
    assert(ahv_usb_input_end(NULL) == AHV_USB_INPUT_ARGUMENT);
    puts("USB input budget, exact fields, source loss and restoration faults passed");
    return 0;
}
