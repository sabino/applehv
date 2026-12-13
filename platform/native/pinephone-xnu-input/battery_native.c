/* SPDX-License-Identifier: MIT */
/* Shared IOPMPowerSource adapter. The builder supplies the exact-hash ABI
 * header after checking every referenced entry against the private kernel. */
#include "battery_native.h"
#include <stddef.h>
#ifndef AHV_NATIVE_INPUT_BINDINGS
#error "native power requires a checked generated input/power binding header"
#endif
typedef void (*Set)(void *, uint32_t);
static void *source;
static int critical;
static void set(uintptr_t address, uint32_t value)
{
    ((Set)address)(source, value);
}
int ahv_battery_publish(void *provider, const AhvBatterySample *s)
{
    int first = !source;
    if (first) {
        source = ((void *(*)(void))(uintptr_t)AHV_POWER_FACTORY)();
        if (!source) return 0;
#ifdef AHV_POWER_ATTACH
        /* 7E18 refuses registerService on an object outside the service plane.
         * Its base start() succeeds without attaching anything. The reviewed
         * legacy path retains its existing publication sequence. */
        if (!provider || !((int (*)(void *, void *))(uintptr_t)AHV_POWER_ATTACH)(source, provider)) {
            ((void (*)(void *))(*(uintptr_t *)(*(uintptr_t *)source + AHV_POWER_RELEASE_SLOT)))(source);
            source = NULL;
            return 0;
        }
#endif
        if (!((int (*)(void *, void *))(uintptr_t)AHV_POWER_START)(source, provider)) {
#ifdef AHV_POWER_ATTACH
            ((void (*)(void *, void *))(uintptr_t)AHV_POWER_DETACH)(source, provider);
#endif
            ((void (*)(void *))(*(uintptr_t *)(*(uintptr_t *)source + AHV_POWER_RELEASE_SLOT)))(source);
            source = NULL;
            return 0;
        }
        ((void (*)(void *, const char *, void *))(uintptr_t)AHV_POWER_SET_NAME)(source, "PinePhoneBattery", NULL);
        void *key = ((void *(*)(const char *))(uintptr_t)AHV_POWER_SYMBOL_CREATE)("CapacityEstimated");
        if (key) {
            void *boolean = *(void **)(uintptr_t)AHV_POWER_BOOLEAN_FALSE;
            ((void (*)(void *, void *, void *))(uintptr_t)AHV_POWER_SET_PROPERTY)(source, key, boolean);
            ((void (*)(void *))(*(uintptr_t *)(*(uintptr_t *)key + AHV_POWER_RELEASE_SLOT)))(key);
        }
    }
    critical = ahv_battery_critical(s, critical);
    set(AHV_POWER_EXTERNAL_CONNECTED, s->external);
    set(AHV_POWER_EXTERNAL_CAPABLE, s->capable);
    set(AHV_POWER_BATTERY_PRESENT, s->present);
    set(AHV_POWER_IS_CHARGING, s->charging);
    set(AHV_POWER_AT_WARNING, s->present && !s->capable && s->percent <= 10u);
    set(AHV_POWER_AT_CRITICAL, (uint32_t)critical);
    set(AHV_POWER_CURRENT_CAPACITY, s->percent);
    set(AHV_POWER_MAX_CAPACITY, AHV_POWER_CAPACITY_SCALE);
    if (s->current_valid) set(AHV_POWER_AMPERAGE, (uint32_t)s->amperage);
    if (s->voltage_valid) set(AHV_POWER_VOLTAGE, s->millivolts);
    ((void (*)(void *))(uintptr_t)AHV_POWER_UPDATE_STATUS)(source);
    if (first) ((void (*)(void *, uint32_t))(uintptr_t)AHV_POWER_REGISTER_SERVICE)(source, 0);
    return first ? 2 : 1;
}
