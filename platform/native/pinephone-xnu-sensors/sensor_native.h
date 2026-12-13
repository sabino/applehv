/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_SENSOR_NATIVE_H
#define APPLEHV_SENSOR_NATIVE_H
#include <stdint.h>
#include "sensor_bus.h"
typedef uintptr_t (*AhvSensorMapIO)(uintptr_t, uint32_t);
typedef uintptr_t (*AhvSensorMapDevice)(uintptr_t, uintptr_t, uintptr_t, uint32_t);
typedef void (*AhvSensorPrint)(const char *, ...);

/* Exact caller contract: ml_io_map returns the starting VA; pmap_map_bd
 * returns the following VA after mapping [physical, physical+4096). The
 * second callback must return VA+4096, not zero/status or the starting VA.
 * Mapping results are diagnostic metadata, including on failure. No MMIO is
 * accessed unless this complete boundary succeeds. */
typedef struct { uintptr_t address,device_end; } AhvSensorMapping;
static inline int ahv_sensor_map_page(AhvSensorMapIO mapper,
                                      AhvSensorMapDevice device,
                                      uint32_t physical,AhvSensorMapping *out)
{
    if(!out) return AHV_SENSOR_INVALID;
    out->address=0;out->device_end=0;
    if(!mapper || !device || (physical&4095u) ||
       physical>UINT32_MAX-4096u) return AHV_SENSOR_INVALID;
    out->address=mapper(physical,4096);
    if(!out->address || (out->address&4095u) ||
       out->address>UINTPTR_MAX-4096u) return AHV_SENSOR_NOT_READY;
    out->device_end=device(out->address,physical,physical+4096u,3);
    return out->device_end==out->address+4096u ? 0 : AHV_SENSOR_NOT_READY;
}

/* Experimental original module. Caller must have selected/verified the exact
 * kernel hash before calling. Prepare probes existing supplies and creates an
 * unpublished service; publish fails until the parent removes the table gate.
 * The caller owns these two MMIO mappings for the rest of this boot. */
int ahv_sensor_prepare(AhvSensorMapIO, AhvSensorMapDevice, AhvSensorPrint,
                        const int8_t axes[9]);
int ahv_sensor_publish(void);
int ahv_sensor_shutdown(void);
int ahv_sensor_dispose(void); /* unpublished only; retains failed cleanup */
#endif
