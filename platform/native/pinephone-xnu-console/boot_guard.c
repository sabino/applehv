/* SPDX-License-Identifier: MIT */
#include "boot_guard.h"

#include <stddef.h>

bool ahv_boot_guard_init(AhvBootGuard *guard, const char *prefix,
                         uint32_t prefix_bytes, uint32_t max_line_bytes,
                         uint32_t max_total_bytes)
{
    if (guard == NULL || prefix == NULL || prefix_bytes == 0 ||
        prefix_bytes > max_line_bytes || max_line_bytes == 0 ||
        max_total_bytes < max_line_bytes) {
        return false;
    }
    *guard = (AhvBootGuard){
        .line_prefix = prefix,
        .prefix_bytes = prefix_bytes,
        .max_line_bytes = max_line_bytes,
        .max_total_bytes = max_total_bytes,
        .prefix_possible = true,
        .result = AHV_BOOT_GUARD_CONTINUE,
    };
    return true;
}

AhvBootGuardResult ahv_boot_guard_feed(AhvBootGuard *guard, uint8_t byte)
{
    if (guard == NULL) {
        return AHV_BOOT_GUARD_LIMIT;
    }
    if (guard->result != AHV_BOOT_GUARD_CONTINUE) {
        return guard->result;
    }
    if (guard->total_bytes >= guard->max_total_bytes) {
        guard->result = AHV_BOOT_GUARD_LIMIT;
        return guard->result;
    }
    guard->total_bytes++;
    if (byte == (uint8_t)'\n' || byte == (uint8_t)'\r') {
        if (guard->prefix_possible &&
            guard->prefix_matched == guard->prefix_bytes) {
            guard->result = AHV_BOOT_GUARD_MATCHED;
            return guard->result;
        }
        guard->line_bytes = 0;
        guard->prefix_matched = 0;
        guard->prefix_possible = true;
        return AHV_BOOT_GUARD_CONTINUE;
    }
    if (guard->line_bytes >= guard->max_line_bytes) {
        guard->result = AHV_BOOT_GUARD_LIMIT;
        return guard->result;
    }
    guard->line_bytes++;
    if (guard->prefix_possible && guard->prefix_matched < guard->prefix_bytes) {
        if (byte == (uint8_t)guard->line_prefix[guard->prefix_matched]) {
            guard->prefix_matched++;
        } else {
            guard->prefix_possible = false;
        }
    }
    return AHV_BOOT_GUARD_CONTINUE;
}
