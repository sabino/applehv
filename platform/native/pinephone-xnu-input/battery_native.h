/* SPDX-License-Identifier: MIT */
#ifndef AHV_BATTERY_NATIVE_H
#define AHV_BATTERY_NATIVE_H
#include "axp803_battery.h"
int ahv_battery_publish(void *provider, const AhvBatterySample *sample);
#endif
