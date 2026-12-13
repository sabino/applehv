/* SPDX-License-Identifier: MIT */
/* Original shutdown policy. AXP803 OFF_CTRL 0x32/bit7 facts:
 * Linux v6.12 include/linux/mfd/axp20x.h and drivers/mfd/axp20x.c.
 * No reference implementation is incorporated. */
#include "poweroff.h"

int ahv_poweroff_request(const AhvPoweroffIO *io, AhvPoweroffResult *r)
{
    if (!io || !r || !io->drain || !io->pmic_read || !io->pmic_write ||
        !io->backlight_off) return AHV_POWEROFF_ARGUMENT;
    *r=(AhvPoweroffResult){0};
    r->drain_status=io->drain(io->context);
    if (r->drain_status) return AHV_POWEROFF_DRAIN;
    r->drained=1;
    if (!io->pmic_read(io->context,0x32,&r->off_before))
        return AHV_POWEROFF_PMIC;
    if (r->off_before&0x80) return AHV_POWEROFF_ALREADY_REQUESTED;
    if (io->backlight_off(io->context)) return AHV_POWEROFF_BACKLIGHT;
    r->backlight_off=1;
    r->off_request=r->off_before|0x80;
    if (!io->pmic_write(io->context,0x32,r->off_request))
        return AHV_POWEROFF_PMIC;
    r->requested=1;
    return 0;
}
