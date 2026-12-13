/* SPDX-License-Identifier: MIT */
#include "geometry.h"

#include <stddef.h>

int ahv_a53_cache_va_plan(uint32_t midr, uint32_t ctr, uint32_t address,
                          uint32_t length, struct ahv_a53_cache_va_plan *out)
{
  uint64_t end;
  uint32_t first;
  uint32_t last;

  if (out == NULL || (midr >> 24) != 0x41u ||
      ((midr >> 4) & 0xfffu) != 0xd03u ||
      ((ctr >> 16) & 0xfu) != 4u)
    {
      return -1;
    }
  first = address & ~63u;
  if (length == 0u)
    {
      out->first_line = first;
      out->line_count = 0;
      return 0;
    }
  end = (uint64_t)address + length;
  if (end > UINT32_MAX)
    {
      return -1;
    }
  last = ((uint32_t)end - 1u) & ~63u;
  out->first_line = first;
  out->line_count = ((last - first) >> 6) + 1u;
  return 0;
}

int ahv_a53_cache_geometry_from_ccsidr(uint32_t ccsidr, uint32_t level,
                                        struct ahv_a53_cache_geometry *out)
{
  uint32_t line_shift;
  uint32_t ways;
  uint32_t sets;
  uint32_t way_shift = 0;
  uint32_t remaining;

  if (out == NULL || level > 1u)
    {
      return -1;
    }

  /* A53 uses the 32-bit CCSIDR format. Its line field is log2(bytes)-4. */
  line_shift = (ccsidr & 7u) + 4u;
  ways = ((ccsidr >> 3) & 0x3ffu) + 1u;
  sets = ((ccsidr >> 13) & 0x7fffu) + 1u;
  if (line_shift != 6u || ways > 16u || sets > 4096u ||
      (uint64_t)(1u << line_shift) * ways * sets > 2u * 1024u * 1024u)
    {
      return -1;
    }

  /* The way field is right-aligned at bit 31. One way emits no way field,
   * avoiding an undefined 32-bit shift when ways - 1 is zero.
   */
  remaining = ways - 1u;
  if (remaining != 0u)
    {
      way_shift = 32u;
      while (remaining != 0u)
        {
          --way_shift;
          remaining >>= 1;
        }
      if ((uint64_t)(sets - 1u) << line_shift >= (1ull << way_shift))
        {
          return -1;
        }
    }

  out->line_bytes = 1u << line_shift;
  out->sets = sets;
  out->ways = ways;
  out->level = level;
  out->set_shift = line_shift;
  out->way_shift = way_shift;
  return 0;
}

int ahv_a53_cache_set_way_operand(const struct ahv_a53_cache_geometry *geometry,
                                  uint32_t set, uint32_t way,
                                  uint32_t *operand)
{
  uint32_t value;

  if (geometry == NULL || operand == NULL || geometry->level > 1u ||
      geometry->line_bytes != 64u || geometry->set_shift != 6u ||
      geometry->ways == 0u || geometry->ways > 16u ||
      geometry->sets == 0u || geometry->sets > 4096u ||
      set >= geometry->sets || way >= geometry->ways ||
      (geometry->ways == 1u && geometry->way_shift != 0u) ||
      (geometry->ways > 1u &&
       (geometry->way_shift < 28u || geometry->way_shift > 31u)))
    {
      return -1;
    }

  value = (geometry->level << 1) | (set << geometry->set_shift);
  if (geometry->ways > 1u)
    {
      value |= way << geometry->way_shift;
    }
  *operand = value;
  return 0;
}
