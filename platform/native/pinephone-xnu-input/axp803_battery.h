/* SPDX-License-Identifier: MIT */
#ifndef AHV_AXP803_BATTERY_H
#define AHV_AXP803_BATTERY_H
#include <stdint.h>
typedef int (*AhvBatteryRead)(void *, uint8_t, uint8_t *);
typedef struct {
    uint8_t source, mode, gauge, adc, vbus_control, limit_control;
    uint8_t present, percent, external, capable, charging, voltage_valid, current_valid;
    uint16_t millivolts, charge_ma, discharge_ma, limit_ma;
    int32_t amperage;
} AhvBatterySample;
/* All-or-nothing read; leaves output unchanged on transport/validity failure.
 * Never enables an ADC or writes PMIC configuration. */
int ahv_battery_sample(AhvBatteryRead read, void *context, AhvBatterySample *out);
int ahv_battery_critical(const AhvBatterySample *sample, int previous);
#endif
