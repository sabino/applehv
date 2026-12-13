/* SPDX-License-Identifier: MIT */
#ifndef AHV_SENSOR_SPAN_GUARD_H
#define AHV_SENSOR_SPAN_GUARD_H
#include <stdint.h>
enum { AHV_SENSOR_SPAN_CONTEXT=-40, AHV_SENSOR_SPAN_RANGE=-41,
       AHV_SENSOR_SPAN_AT_FAULT=-42, AHV_SENSOR_SPAN_AT_FORMAT=-43,
       AHV_SENSOR_SPAN_FOREIGN=-44, AHV_SENSOR_SPAN_DESCRIPTOR=-45,
       AHV_SENSOR_SPAN_PERMISSION=-46, AHV_SENSOR_SPAN_EXECUTE=-47,
       AHV_SENSOR_SPAN_ALIAS=-48, AHV_SENSOR_SPAN_REPEAT=-49,
       AHV_SENSOR_SPAN_MEMORY=-50 };
/* One exact sensor-only trial preflight, before its first CRC or call.
 * Checks five current stage-1 pages and safely reads their descriptors.
 * No execution, cache-policy change, or complete alias audit is claimed. */
int ahv_sensor_span_guard(void (*print)(const char *, ...));
#endif
