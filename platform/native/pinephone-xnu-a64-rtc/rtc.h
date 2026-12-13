/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A64_RTC_H
#define APPLEHV_A64_RTC_H

#include <stdint.h>

#define A64_RTC_PHYSICAL 0x01f00000u
#define A64_RTC_DEVICE_PAGE_BYTES 0x1000u
#define A64_RTC_YMD 0x10u
#define A64_RTC_HMS 0x14u

typedef uint32_t (*A64RtcRead32)(void *context, unsigned offset);
typedef uintptr_t (*A64RtcMapIo)(uintptr_t physical, uintptr_t bytes);
typedef uintptr_t (*A64RtcMapDevice)(uintptr_t virtual_address,
                                     uintptr_t physical_start,
                                     uintptr_t physical_end,
                                     uint32_t mode);

/* ml_io_map reserves a VA but can leave the RTC at XNU's ordinary RAM index.
 * Remap the whole page with the proven Device descriptor before first read. */
uintptr_t a64_rtc_map_device(A64RtcMapIo map_io,
                             A64RtcMapDevice map_device);

/* Linux/PinePhone epoch policy: the six-bit year is relative to 1970.
 * Invalid or unstable input returns zero without changing *seconds.
 */
int a64_rtc_decode_utc(uint32_t ymd, uint32_t hms, uint32_t *seconds);
int a64_rtc_read_utc(A64RtcRead32 read32, void *context, uint32_t *seconds);

#endif
