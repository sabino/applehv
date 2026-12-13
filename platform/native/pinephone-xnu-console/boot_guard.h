/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_BOOT_GUARD_H
#define APPLEHV_PINEPHONE_XNU_BOOT_GUARD_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    AHV_BOOT_GUARD_CONTINUE = 0,
    AHV_BOOT_GUARD_MATCHED = 1,
    AHV_BOOT_GUARD_LIMIT = 2,
} AhvBootGuardResult;

typedef struct {
    const char *line_prefix;
    uint32_t prefix_bytes;
    uint32_t max_line_bytes;
    uint32_t max_total_bytes;
    uint32_t total_bytes;
    uint32_t line_bytes;
    uint32_t prefix_matched;
    bool prefix_possible;
    AhvBootGuardResult result;
} AhvBootGuard;

/* Match a line prefix only after its terminating CR or LF. Bounds stop output
 * if the expected line never arrives. The caller decides how to stop.
 */
bool ahv_boot_guard_init(AhvBootGuard *guard, const char *prefix,
                         uint32_t prefix_bytes, uint32_t max_line_bytes,
                         uint32_t max_total_bytes);
AhvBootGuardResult ahv_boot_guard_feed(AhvBootGuard *guard, uint8_t byte);

#endif
