/* SPDX-License-Identifier: MIT */
#include "swp_bridge.h"
#include "swp_emulate.h"
#include <stddef.h>

#if UINTPTR_MAX == UINT32_MAX
_Static_assert(offsetof(struct ahv_swp_kernel_ops, stock_undef) == 8u,
               "A32 bridge callback offsets changed");
_Static_assert(offsetof(struct ahv_swp_kernel_ops, stock_abort) == 12u,
               "A32 bridge callback offsets changed");
#endif

struct dispatch_context {
  const struct ahv_swp_binding *binding;
  struct ahv_swp_access_receipt access;
};

static int read_user(uint32_t user, void *destination, uint32_t length,
                     void *context)
{
  struct dispatch_context *dispatch = context;
  return dispatch->binding->kernel->copyin((const void *)(uintptr_t)user,
                                          destination, length);
}

static int exchange_user(uint32_t address, uint32_t source, unsigned width,
                         uint32_t *old_value, void *context)
{
  struct dispatch_context *dispatch = context;
  return ahv_swp_exchange_a53_checked(address, source, width, old_value,
                                      dispatch->binding->platform,
                                      &dispatch->access) != AHV_SWP_ACCESS_OK;
}

enum ahv_swp_bridge_action ahv_swp_dispatch(
    uint32_t saved[20], const struct ahv_swp_binding *binding)
{
  struct dispatch_context context = {
    binding, { AHV_SWP_ACCESS_UNSUPPORTED, 0u, 0u, 0u, 0u, 0u }
  };
  enum ahv_swp_result result;
  if (saved == 0 || binding == 0 || binding->kernel == 0 ||
      binding->platform == 0 || binding->kernel->current_thread == 0 ||
      binding->kernel->copyin == 0 || binding->kernel->stock_undef == 0 ||
      binding->kernel->stock_abort == 0)
    return AHV_SWP_BRIDGE_STOCK_UNDEF;
  result = ahv_try_emulate_user_swp(saved, binding->kernel->current_thread(),
                                   read_user, exchange_user, &context, 0);
  if (result == AHV_SWP_EMULATED || result == AHV_SWP_CONDITION_FALSE)
    return AHV_SWP_BRIDGE_USER_RETURN;
  if (result != AHV_SWP_MEMORY_FAULT)
    return AHV_SWP_BRIDGE_STOCK_UNDEF;
  if (context.access.result == AHV_SWP_ACCESS_RETRY)
    return AHV_SWP_BRIDGE_USER_RETURN;
  if (context.access.result == AHV_SWP_ACCESS_USER_FAULT)
    {
      /* The backend has already restored the caller's interrupt masks.
       * PC/Rd and all other user registers remain untouched for stock VM. */
      saved[17] = context.access.dfsr;
      saved[18] = context.access.dfar;
      return AHV_SWP_BRIDGE_USER_DATA_ABORT;
    }
  return AHV_SWP_BRIDGE_STOCK_UNDEF;
}
