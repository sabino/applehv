/* SPDX-License-Identifier: MIT */
#include "axp803_battery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint8_t regs[256]; int fail, calls; } Fixture;
static int read_reg(void *context, uint8_t reg, uint8_t *value)
{
    Fixture *f = context;
    static const uint8_t allowed[] = {0,1,0xb9,0x82,0x30,0x35,0x78,0x79,0x7a,0x7b,0x7c,0x7d};
    assert((unsigned)f->calls < sizeof(allowed));
    assert(reg == allowed[f->calls]);
    if (f->calls++ == f->fail) return 0;
    *value = f->regs[reg]; return 1;
}
static int sample(Fixture *f, AhvBatterySample *s)
{
    f->calls = 0; return ahv_battery_sample(read_reg, f, s);
}
int main(void)
{
    Fixture f = {{0}, -1, 0};
    f.regs[0] = 0xfe; f.regs[1] = 0x70; f.regs[0xb9] = 0xa5;
    f.regs[0x82] = 0xe1; f.regs[0x30] = 1; f.regs[0x35] = 0x18;
    f.regs[0x78] = 0xd6; f.regs[0x79] = 0xf8; /* reserved high bits ignored */
    f.regs[0x7a] = 1; f.regs[0x7b] = 0xfd;
    AhvBatterySample s;
    assert(sample(&f, &s));
    assert(s.percent == 37 && s.present && s.external && s.capable && s.charging);
    assert(s.millivolts == 3775 && s.voltage_valid && s.current_valid);
    assert(s.charge_ma == 29 && s.amperage == 29 && s.limit_ma == 500);
    f.regs[0] = 0x38; f.regs[0x7c] = 0x12; f.regs[0x7d] = 0x0c;
    assert(sample(&f, &s));
    assert(!s.charging && s.external && s.capable && s.amperage == -271);
    for (int i = 0; i < 12; ++i) {
        AhvBatterySample before = s; f.fail = i;
        assert(!sample(&f, &s) && memcmp(&before, &s, sizeof(s)) == 0);
    }
    f.fail = -1;
    for (unsigned invalid = 0; invalid < 3; ++invalid) {
        AhvBatterySample before = s;
        f.regs[1] = invalid == 0 ? 0x20 : 0x70;
        f.regs[0xb9] = invalid == 1 ? 37 : 0xe5;
        assert(!sample(&f, &s) && memcmp(&before, &s, sizeof(s)) == 0);
    }
    f.regs[1] = 0x10; /* no installed battery, detection valid */
    assert(sample(&f, &s) && !s.present && !s.charging && !s.voltage_valid);
    assert(!ahv_battery_critical(&s, 1));
    f.regs[1] = 0x70; f.regs[0xb9] = 0x80; f.regs[0] = 0; f.regs[0x82] = 0;
    assert(sample(&f, &s) && !s.voltage_valid && !s.current_valid);
    assert(ahv_battery_critical(&s, 0));
    s.percent = 3; assert(!ahv_battery_critical(&s, 0) && ahv_battery_critical(&s, 1));
    s.percent = 5; assert(!ahv_battery_critical(&s, 1));
    s.percent = 1; s.capable = 1; assert(!ahv_battery_critical(&s, 1));
    const unsigned limits[] = {100,500,900,1500,2000,2500,3000,3500,4000,4000,4000,4000,4000,4000,4000,4000};
    for (unsigned i = 0; i < 16; ++i) {
        f.regs[0x35] = (uint8_t)(i << 4);
        assert(sample(&f, &s) && s.limit_ma == limits[i]);
    }
    f.regs[0] = 0x10; assert(sample(&f, &s) && !s.capable && !s.external);
    assert(!ahv_battery_sample(NULL, &f, &s));
    puts("AXP803_READ_ONLY_BATTERY_PASS");
    return 0;
}
