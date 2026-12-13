/* SPDX-License-Identifier: MIT */
#include "swp_platform_a53.h"

int ahv_swp_a53_enter(void *context, struct ahv_swp_critical_token *token)
{
  const struct ahv_swp_a53_context *platform = context;
  AhvA53RuntimeSample sample;
  if (platform == 0 || token == 0 || platform->lifecycle == 0 ||
      platform->ram == 0 || platform->ram_count == 0u)
    return -1;
  token->previous_cpsr = ahv_swp_mask_if();
  ahv_a53_read_runtime_sample(&sample);
  if (ahv_a53_runtime_eligible(platform->lifecycle, &sample) != AHV_A53_OK)
    {
      ahv_swp_restore_if(token->previous_cpsr);
      return -1;
    }
  return 0;
}

void ahv_swp_a53_leave(void *context,
                     const struct ahv_swp_critical_token *token)
{
  (void)context;
  ahv_swp_restore_if(token->previous_cpsr);
}

int ahv_swp_a53_allow_translation(void *context, uint32_t user_va,
                                 unsigned width, uint32_t par)
{
  const struct ahv_swp_a53_context *platform = context;
  const uint32_t pa = (par & 0xfffff000u) | (user_va & 0xfffu);
  if (platform == 0 || platform->ram == 0 ||
      (width != 1u && width != 4u)) return 0;
  for (unsigned i = 0; i < platform->ram_count; ++i)
    {
      const struct ahv_swp_ram_region *region = &platform->ram[i];
      if (region->size >= width && pa >= region->physical_start &&
          pa - region->physical_start <= region->size - width &&
          region->size - 1u <= UINT32_MAX - region->physical_start &&
          region->par_attributes == (par & 0xfffu))
        return 1;
    }
  return 0;
}
