/* SPDX-License-Identifier: MIT
 * AArch32 cache set/way operand geometry for the Cortex-A53 entry adapter.
 */
#ifndef APPLEHV_A53_CACHE_GEOMETRY_H
#define APPLEHV_A53_CACHE_GEOMETRY_H

#include <stdint.h>

struct ahv_a53_cache_geometry {
  uint32_t line_bytes;
  uint32_t sets;
  uint32_t ways;
  uint32_t level;
  uint32_t set_shift;
  uint32_t way_shift; /* Zero for a one-way cache; no way bits are emitted. */
};

struct ahv_a53_cache_va_plan {
  uint32_t first_line;
  uint32_t line_count;
};

/* Host-side validation of the A53 VA-range entry's geometry and bounds.
 * ctr is the AArch32 CTR register; no cache maintenance is performed here.
 */
int ahv_a53_cache_va_plan(uint32_t midr, uint32_t ctr, uint32_t address,
                          uint32_t length, struct ahv_a53_cache_va_plan *out);

/* Decode legacy, non-CCIDX CCSIDR. Level is zero-based and at most 1. */
int ahv_a53_cache_geometry_from_ccsidr(uint32_t ccsidr, uint32_t level,
                                        struct ahv_a53_cache_geometry *out);

/* Return the DC CISW operand for a validated set/way pair. */
int ahv_a53_cache_set_way_operand(const struct ahv_a53_cache_geometry *geometry,
                                  uint32_t set, uint32_t way,
                                  uint32_t *operand);

#endif
