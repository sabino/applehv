/* SPDX-License-Identifier: MIT */
#include "cache_a32.h"
#include "geometry.h"

#include <stdint.h>

#if !defined(__arm__)
#error "This hardware helper requires AArch32; host tests use geometry.c only"
#endif

static inline void ahv_dsb(void)
{
  __asm__ volatile("dsb sy" ::: "memory");
}

static inline void ahv_isb(void)
{
  __asm__ volatile("isb sy" ::: "memory");
}

int ahv_a53_clean_invalidate_all(void)
{
  uint32_t midr;
  uint32_t clidr;
  uint32_t original_csselr;
  uint32_t loc;
  uint32_t level;
  int result = 0;

  __asm__ volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(midr));
  if ((midr >> 24) != 0x41u || ((midr >> 4) & 0xfffu) != 0xd03u)
    {
      return -1;
    }

  __asm__ volatile("mrc p15, 1, %0, c0, c0, 1" : "=r"(clidr));
  loc = (clidr >> 24) & 7u;
  if (loc == 0u || loc > 2u || ((clidr & 7u) != 2u &&
                                (clidr & 7u) != 3u && (clidr & 7u) != 4u))
    {
      return -1;
    }

  __asm__ volatile("mrc p15, 2, %0, c0, c0, 0" : "=r"(original_csselr));
  ahv_dsb();
  for (level = 0; level < loc; ++level)
    {
      uint32_t type = (clidr >> (level * 3u)) & 7u;
      uint32_t selection = level << 1;
      uint32_t ccsidr;
      uint32_t way;
      uint32_t set;
      struct ahv_a53_cache_geometry geometry;

      if (type == 0u || type == 1u)
        {
          continue;
        }
      if (type > 4u)
        {
          result = -1;
          break;
        }
      __asm__ volatile("mcr p15, 2, %0, c0, c0, 0" :: "r"(selection));
      ahv_isb();
      __asm__ volatile("mrc p15, 1, %0, c0, c0, 0" : "=r"(ccsidr));
      if (ahv_a53_cache_geometry_from_ccsidr(ccsidr, level, &geometry) != 0)
        {
          result = -1;
          break;
        }
      for (way = 0; way < geometry.ways; ++way)
        {
          for (set = 0; set < geometry.sets; ++set)
            {
              uint32_t operand;
              if (ahv_a53_cache_set_way_operand(&geometry, set, way,
                                                 &operand) != 0)
                {
                  result = -1;
                  break;
                }
              __asm__ volatile("mcr p15, 0, %0, c7, c14, 2" :: "r"(operand)
                               : "memory");
            }
          if (result != 0)
            {
              break;
            }
        }
      if (result != 0)
        {
          break;
        }
    }
  ahv_dsb();
  __asm__ volatile("mcr p15, 2, %0, c0, c0, 0" :: "r"(original_csselr));
  ahv_isb();
  return result;
}
