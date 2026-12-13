/* SPDX-License-Identifier: MIT */
/* Original implementation from AXP803 datasheet rev 1.0 pp.49,60,63,71-74,79. */
#include "axp803_battery.h"
static uint16_t adc12(uint8_t high, uint8_t low)
{
    return (uint16_t)(((uint16_t)high << 4) | (low & 15u));
}
int ahv_battery_sample(AhvBatteryRead read, void *context, AhvBatterySample *out)
{
    static const uint8_t regs[] = {0, 1, 0xb9, 0x82, 0x30, 0x35,
                                  0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d};
    uint8_t raw[sizeof(regs)];
    if (!read || !out) return 0;
    for (unsigned i = 0; i < sizeof(regs); ++i)
        if (!read(context, regs[i], &raw[i])) return 0;
    if (!(raw[1] & 0x10u)) return 0; /* battery detection not valid yet */
    AhvBatterySample s = {0};
    s.source = raw[0]; s.mode = raw[1]; s.gauge = raw[2]; s.adc = raw[3];
    s.vbus_control = raw[4]; s.limit_control = raw[5];
    s.present = !!(raw[1] & 0x20u);
    if (s.present && (!(raw[2] & 0x80u) || (raw[2] & 127u) > 100u)) return 0;
    s.percent = s.present ? raw[2] & 127u : 0u;
    s.external = !!(raw[0] & 0xa0u);
    s.capable = ((raw[0] & 0xc0u) == 0xc0u) || ((raw[0] & 0x30u) == 0x30u);
    s.charging = s.present && !!(raw[0] & 4u);
    s.voltage_valid = s.present && !!(raw[3] & 0x80u);
    s.current_valid = s.present && !!(raw[3] & 0x40u);
    s.millivolts = adc12(raw[6], raw[7]) * 11u / 10u;
    s.charge_ma = adc12(raw[8], raw[9]);
    s.discharge_ma = adc12(raw[10], raw[11]);
    s.amperage = (int32_t)s.charge_ma - s.discharge_ma;
    unsigned limit = raw[5] >> 4;
    s.limit_ma = limit == 0 ? 100u : limit == 1 ? 500u : limit == 2 ? 900u :
                 limit < 8 ? (uint16_t)(limit * 500u) : 4000u;
    *out = s;
    return 1;
}
int ahv_battery_critical(const AhvBatterySample *s, int previous)
{
    return s && s->present && !s->capable &&
           s->percent < (previous ? 5u : 3u);
}
