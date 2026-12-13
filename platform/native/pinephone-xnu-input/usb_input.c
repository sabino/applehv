/* SPDX-License-Identifier: MIT */
/* Original field transaction; register facts and source review: chapter 86. */
#include "usb_input.h"
static int field(AhvUsbInput *p, uint8_t reg, uint8_t mask, uint8_t value)
{
    uint8_t old, actual;
    if (!p->io.read(p->io.context, reg, &old)) return 0;
    uint8_t wanted = (old & (uint8_t)~mask) | (value & mask);
    return (old == wanted || p->io.write(p->io.context, reg, wanted)) &&
           p->io.read(p->io.context, reg, &actual) && actual == wanted;
}
int ahv_usb_input_end(AhvUsbInput *p)
{
    if (!p) return AHV_USB_INPUT_ARGUMENT;
    if (!p->active) return 0;
    p->restore_pending = 1;
    /* Restore conservative current before BC detection. Even a failed
     * transport can have applied a write; verify both restored fields. */
    if (!field(p, 0x35, 0xf0, p->limit_before) ||
        !field(p, 0x2c, 1, p->bc_before)) return AHV_USB_INPUT_RESTORE;
    p->active = p->restore_pending = 0;
    return 0;
}
static int fail(AhvUsbInput *p, int error)
{
    return ahv_usb_input_end(p) ? AHV_USB_INPUT_RESTORE : error;
}
static int source(AhvUsbInput *p)
{
    uint8_t input, mode;
    if (!p->io.read(p->io.context, 0, &input) ||
        !p->io.read(p->io.context, 1, &mode)) return AHV_USB_INPUT_IO;
    /* VBUS present and in use; valid installed battery, upper status clear.
     * These are prerequisites, not source-current negotiation. */
    return (input & 0x30u) == 0x30u && (mode & 0xb0u) == 0x30u ?
           0 : AHV_USB_INPUT_SOURCE;
}
int ahv_usb_input_begin(AhvUsbInput *p, const AhvUsbInputIO *io,
                        uint32_t verified_source_ma)
{
    if (!p || !io || !io->read || !io->write || p->active ||
        verified_source_ma < 900u) return AHV_USB_INPUT_ARGUMENT;
    *p = (AhvUsbInput){.io = *io};
    int rc = source(p);
    if (rc) return rc;
    if (!io->read(io->context, 0x35, &p->limit_before) ||
        !io->read(io->context, 0x2c, &p->bc_before)) return AHV_USB_INPUT_IO;
    if ((p->limit_before & 0xf0u) != 0x10u) return AHV_USB_INPUT_SOURCE;
    p->active = 1;
    /* BC completion can overwrite REG35; suspend only its enable bit. */
    if (!field(p, 0x2c, 1, 0) || !field(p, 0x35, 0xf0, 0x20))
        return fail(p, AHV_USB_INPUT_IO);
    rc = source(p);
    return rc ? fail(p, rc) : 0;
}
int ahv_usb_input_check(AhvUsbInput *p)
{
    if (!p) return AHV_USB_INPUT_ARGUMENT;
    if (!p->active) return 0;
    if (p->restore_pending) return ahv_usb_input_end(p);
    int rc = source(p);
    if (rc) return fail(p, rc);
    uint8_t limit, bc;
    if (!p->io.read(p->io.context, 0x35, &limit) ||
        !p->io.read(p->io.context, 0x2c, &bc)) return fail(p, AHV_USB_INPUT_IO);
    if ((limit & 0xf0u) != 0x20u || (bc & 1u))
        return fail(p, AHV_USB_INPUT_SOURCE);
    return 0;
}
