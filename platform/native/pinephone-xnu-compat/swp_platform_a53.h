/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_SWP_PLATFORM_A53_H
#define APPLEHV_SWP_PLATFORM_A53_H
#include "swp_backend.h"
#include "../pinephone-xnu-a53-lifecycle/lifecycle.h"

struct ahv_swp_ram_region {
  uint32_t physical_start;
  uint32_t size;
  uint32_t par_attributes; /* Exact approved PAR[11:0], including SH/NOS. */
};
struct ahv_swp_a53_context {
  const AhvA53Lifecycle *lifecycle;
  const struct ahv_swp_ram_region *ram;
  unsigned ram_count;
};
/* The immutable lifecycle receipt, RAM whitelist, code, stack and tables
 * must stay resident. The integrator additionally excludes DMA/external
 * writers and table/regime changes until leave; this is not a page pinning
 * or multiprocessor interface. */
int ahv_swp_a53_enter(void *context, struct ahv_swp_critical_token *token);
void ahv_swp_a53_leave(void *context,
                     const struct ahv_swp_critical_token *token);
int ahv_swp_a53_allow_translation(void *context, uint32_t user_va,
                                 unsigned width, uint32_t par);
#endif
