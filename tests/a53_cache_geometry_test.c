/* SPDX-License-Identifier: MIT */
#include "geometry.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t ccsidr(uint32_t line_field, uint32_t sets, uint32_t ways)
{
  return ((sets - 1u) << 13) | ((ways - 1u) << 3) | line_field;
}

static void all_a53_l1_lines_once(void)
{
  struct ahv_a53_cache_geometry g;
  unsigned char seen[4][128] = {{0}};
  uint32_t set;
  uint32_t way;
  uint32_t count = 0;

  assert(ahv_a53_cache_geometry_from_ccsidr(ccsidr(2, 128, 4), 0, &g) == 0);
  assert(g.line_bytes == 64 && g.set_shift == 6 && g.way_shift == 30);
  for (way = 0; way < g.ways; ++way)
    {
      for (set = 0; set < g.sets; ++set)
        {
          uint32_t operand;
          uint32_t decoded_set;
          uint32_t decoded_way;
          assert(ahv_a53_cache_set_way_operand(&g, set, way,
                                                &operand) == 0);
          decoded_set = (operand >> 6) & 127u;
          decoded_way = operand >> 30;
          assert(decoded_set == set && decoded_way == way);
          assert(seen[decoded_way][decoded_set] == 0);
          seen[decoded_way][decoded_set] = 1;
          ++count;
        }
    }
  assert(count == 512);
  for (way = 0; way < 4; ++way)
    {
      for (set = 0; set < 128; ++set)
        {
          assert(seen[way][set] == 1);
        }
    }

  /* The old kernel's 0x20 stride would visit only 64 unique sets. */
  for (set = 0; set < 128; ++set)
    {
      assert(((set * 32u) >> 6) == set / 2u);
    }
}

static void direct_mapped_and_level(void)
{
  struct ahv_a53_cache_geometry g;
  uint32_t operand = 0xffffffffu;
  assert(ahv_a53_cache_geometry_from_ccsidr(ccsidr(2, 128, 1), 1, &g) == 0);
  assert(g.way_shift == 0 && g.ways == 1);
  assert(ahv_a53_cache_set_way_operand(&g, 127, 0, &operand) == 0);
  assert(operand == (127u << 6) + 2u);
  assert(ahv_a53_cache_set_way_operand(&g, 127, 1, &operand) == -1);
  assert(ahv_a53_cache_set_way_operand(&g, 128, 0, &operand) == -1);
}

static void rejects_unrepresentable_geometry(void)
{
  struct ahv_a53_cache_geometry g;
  uint32_t operand;
  assert(ahv_a53_cache_geometry_from_ccsidr(ccsidr(2, 128, 4), 0,
                                              NULL) == -1);
  assert(ahv_a53_cache_geometry_from_ccsidr(ccsidr(2, 128, 4), 2,
                                              &g) == -1);
  assert(ahv_a53_cache_geometry_from_ccsidr(ccsidr(1, 128, 4), 0,
                                              &g) == -1);
  assert(ahv_a53_cache_geometry_from_ccsidr(ccsidr(2, 128, 17), 0,
                                              &g) == -1);
  assert(ahv_a53_cache_geometry_from_ccsidr(ccsidr(2, 4096, 16), 1,
                                              &g) == -1);
  assert(ahv_a53_cache_set_way_operand(NULL, 0, 0, &operand) == -1);
  assert(ahv_a53_cache_set_way_operand(&g, 0, 0, NULL) == -1);
}

static void va_range_boundaries(void)
{
  const uint32_t a53_midr = 0x410fd034u;
  const uint32_t a53_ctr = 4u << 16;
  struct ahv_a53_cache_va_plan plan = {0, 0};

  assert(ahv_a53_cache_va_plan(a53_midr, a53_ctr, 0x1000u, 4u,
                               &plan) == 0);
  assert(plan.first_line == 0x1000u && plan.line_count == 1u);
  assert(ahv_a53_cache_va_plan(a53_midr, a53_ctr, 0x103fu, 1u,
                               &plan) == 0);
  assert(plan.first_line == 0x1000u && plan.line_count == 1u);
  assert(ahv_a53_cache_va_plan(a53_midr, a53_ctr, 0x103fu, 2u,
                               &plan) == 0);
  assert(plan.first_line == 0x1000u && plan.line_count == 2u);
  assert(ahv_a53_cache_va_plan(a53_midr, a53_ctr, 0xffffffc0u, 63u,
                               &plan) == 0);
  assert(plan.first_line == 0xffffffc0u && plan.line_count == 1u);
  assert(ahv_a53_cache_va_plan(a53_midr, a53_ctr, 0xffffffffu, 0u,
                               &plan) == 0);
  assert(plan.first_line == 0xffffffc0u && plan.line_count == 0u);

  plan.first_line = 0xdeadbeefu;
  plan.line_count = 0xfeedfaceu;
  assert(ahv_a53_cache_va_plan(a53_midr, a53_ctr, 0xffffffffu, 1u,
                               &plan) == -1);
  assert(plan.first_line == 0xdeadbeefu &&
         plan.line_count == 0xfeedfaceu);
  assert(ahv_a53_cache_va_plan(a53_midr, a53_ctr, 0x1000u, 4u,
                               NULL) == -1);
  assert(ahv_a53_cache_va_plan(0x410fd044u, a53_ctr, 0x1000u, 4u,
                               &plan) == -1);
  assert(ahv_a53_cache_va_plan(a53_midr, 3u << 16, 0x1000u, 4u,
                               &plan) == -1);
}

int main(void)
{
  all_a53_l1_lines_once();
  direct_mapped_and_level();
  rejects_unrepresentable_geometry();
  va_range_boundaries();
  puts("A53_CACHE_GEOMETRY_PASS");
  return 0;
}
