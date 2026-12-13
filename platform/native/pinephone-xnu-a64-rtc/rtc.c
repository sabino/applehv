/* SPDX-License-Identifier: MIT
 * Original A64 calendar reader. Register layout: Allwinner A64 User Manual
 * rev 1.1, RTC_YY_MM_DD / RTC_HH_MM_SS. Epoch policy: Linux rtc-sun6i.
 * No Apple code, kernel addresses, or hardware writes.
 */
#include "rtc.h"

uintptr_t a64_rtc_map_device(A64RtcMapIo map_io,
                             A64RtcMapDevice map_device)
{
    if (!map_io || !map_device) {
        return 0;
    }
    uintptr_t virtual_address = map_io(A64_RTC_PHYSICAL,
                                       A64_RTC_DEVICE_PAGE_BYTES);
    if (!virtual_address ||
        map_device(virtual_address, A64_RTC_PHYSICAL,
                   A64_RTC_PHYSICAL + A64_RTC_DEVICE_PAGE_BYTES, 3u) !=
                       virtual_address + A64_RTC_DEVICE_PAGE_BYTES) {
        return 0;
    }
    return virtual_address;
}

static int leap(unsigned year)
{
    return year % 4u == 0 && (year % 100u != 0 || year % 400u == 0);
}

static unsigned days_in_month(unsigned year, unsigned month)
{
    static const uint8_t lengths[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    return lengths[month - 1] + (month == 2 && leap(year));
}

int a64_rtc_decode_utc(uint32_t ymd, uint32_t hms, uint32_t *seconds)
{
    unsigned year = 1970u + ((ymd >> 16) & 63u);
    unsigned month = (ymd >> 8) & 15u;
    unsigned day = ymd & 31u;
    unsigned hour = (hms >> 16) & 31u;
    unsigned minute = (hms >> 8) & 63u;
    unsigned second = hms & 63u;
    if (!seconds || month < 1 || month > 12 || day < 1 ||
        day > days_in_month(year, month) || hour > 23 ||
        minute > 59 || second > 59 || (hms >> 29) == 7u) {
        return 0;
    }
    /* LEAP is software-set; derive Gregorian validity from the year. */
    uint32_t days = day - 1u;
    for (unsigned current = 1970; current < year; current++) {
        days += 365u + leap(current);
    }
    for (unsigned current = 1; current < month; current++) {
        days += days_in_month(year, current);
    }
    *seconds = days * 86400u + hour * 3600u + minute * 60u + second;
    return 1;
}

int a64_rtc_read_utc(A64RtcRead32 read32, void *context, uint32_t *seconds)
{
    if (!read32 || !seconds) {
        return 0;
    }
    for (unsigned attempt = 0; attempt < 8; attempt++) {
        uint32_t ymd = read32(context, A64_RTC_YMD);
        uint32_t hms = read32(context, A64_RTC_HMS);
        uint32_t check_ymd = read32(context, A64_RTC_YMD);
        uint32_t check_hms = read32(context, A64_RTC_HMS);
        if (ymd == check_ymd && hms == check_hms) {
            return a64_rtc_decode_utc(ymd, hms, seconds);
        }
    }
    return 0;
}
