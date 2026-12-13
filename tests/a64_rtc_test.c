/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "rtc.h"

#define YMD(year, month, day) (((year) - 1970u) << 16 | (month) << 8 | (day))
#define HMS(hour, minute, second) ((hour) << 16 | (minute) << 8 | (second))

typedef struct {
    unsigned index;
    int unstable;
} Reader;

static unsigned map_calls;
static unsigned device_calls;
static uintptr_t map_io(uintptr_t physical, uintptr_t bytes)
{
    assert(physical == A64_RTC_PHYSICAL);
    assert(bytes == A64_RTC_DEVICE_PAGE_BYTES);
    map_calls++;
    return 0xe1000000u;
}

static uintptr_t map_device(uintptr_t address, uintptr_t start,
                            uintptr_t end, uint32_t mode)
{
    assert(address == 0xe1000000u);
    assert(start == A64_RTC_PHYSICAL);
    assert(end == start + A64_RTC_DEVICE_PAGE_BYTES);
    assert(mode == 3u);
    device_calls++;
    return address + A64_RTC_DEVICE_PAGE_BYTES;
}

static uint32_t rollover_reader(void *opaque, unsigned offset)
{
    Reader *reader = opaque;
    unsigned index = reader->index++;
    assert(offset == ((index & 1u) ? A64_RTC_HMS : A64_RTC_YMD));
    if (reader->unstable) {
        return (index & 1u) ? index & 59u : YMD(2024u, 3u, 1u);
    }
    if (index < 2) {
        return index == 0 ? YMD(2024u, 2u, 29u) : HMS(23u, 59u, 59u);
    }
    return (index & 1u) ? 0 : YMD(2024u, 3u, 1u);
}

int main(void)
{
    assert(a64_rtc_map_device(map_io, map_device) == 0xe1000000u);
    assert(map_calls == 1 && device_calls == 1);
    assert(a64_rtc_map_device(NULL, map_device) == 0);
    assert(a64_rtc_map_device(map_io, NULL) == 0);
    assert(map_calls == 1 && device_calls == 1);
    const struct { uint32_t ymd, hms, seconds; } cases[] = {
        {YMD(1970u, 1u, 1u), 0, 0},
        {YMD(2000u, 1u, 1u), 0, 946684800u},
        {YMD(2024u, 2u, 29u), 0, 1709164800u},
        {YMD(2024u, 3u, 1u), 0, 1709251200u},
        {YMD(2000u, 1u, 1u), HMS(23u, 59u, 59u), 946771199u},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        uint32_t seconds = 0xffffffffu;
        assert(a64_rtc_decode_utc(cases[i].ymd, cases[i].hms, &seconds));
        assert(seconds == cases[i].seconds);
    }
    uint32_t seconds = 0x12345678u;
    assert(!a64_rtc_decode_utc(YMD(2023u, 2u, 29u), 0, &seconds));
    assert(!a64_rtc_decode_utc(YMD(2024u, 4u, 31u), 0, &seconds));
    assert(!a64_rtc_decode_utc(YMD(2024u, 0u, 1u), 0, &seconds));
    assert(!a64_rtc_decode_utc(YMD(2024u, 1u, 1u), HMS(24u, 0u, 0u), &seconds));
    assert(!a64_rtc_decode_utc(YMD(2024u, 1u, 1u), HMS(0u, 60u, 0u), &seconds));
    assert(!a64_rtc_decode_utc(YMD(2024u, 1u, 1u), HMS(0u, 0u, 60u), &seconds));
    assert(!a64_rtc_decode_utc(YMD(2024u, 1u, 1u), 7u << 29, &seconds));
    assert(seconds == 0x12345678u);
    assert(!a64_rtc_decode_utc(YMD(2024u, 1u, 1u), 0, NULL));
    Reader reader = {0, 0};
    assert(a64_rtc_read_utc(rollover_reader, &reader, &seconds));
    assert(seconds == 1709251200u && reader.index == 8);
    reader.index = 0;
    reader.unstable = 1;
    seconds = 0x12345678u;
    assert(!a64_rtc_read_utc(rollover_reader, &reader, &seconds));
    assert(seconds == 0x12345678u && reader.index == 32);
    assert(!a64_rtc_read_utc(NULL, &reader, &seconds));
    return 0;
}
