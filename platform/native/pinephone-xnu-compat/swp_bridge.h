/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_SWP_BRIDGE_H
#define APPLEHV_SWP_BRIDGE_H
#include "swp_backend.h"

enum ahv_swp_bridge_action {
  AHV_SWP_BRIDGE_STOCK_UNDEF = 0,
  AHV_SWP_BRIDGE_USER_RETURN = 1,
  AHV_SWP_BRIDGE_USER_DATA_ABORT = 2
};
struct ahv_swp_kernel_ops {
  uintptr_t (*current_thread)(void);
  int (*copyin)(const void *user, void *kernel, uint32_t count);
  void (*stock_undef)(uint32_t saved[20], uintptr_t original_argument);
  void (*stock_abort)(uint32_t saved[20], uint32_t exception_type);
};
struct ahv_swp_binding {
  const struct ahv_swp_kernel_ops *kernel;
  const struct ahv_swp_platform_ops *platform;
};
/* Both supported layouts have a 17-word register prefix followed by DFSR,
 * DFAR and one untouched spare word. The decoder implementation is shared
 * unchanged. No global recursion flag may survive a stock VM handoff. */
enum ahv_swp_bridge_action ahv_swp_dispatch(
    uint32_t saved[20], const struct ahv_swp_binding *binding);

/* Supplied by the exact-build binder as data, never hardcoded here. Its
 * callbacks/pointers must be prevalidated before installing the hook.
 * The A32 entry requires ARM state and -ffixed-r9 -mfloat-abi=soft for C. */
extern const struct ahv_swp_binding ahv_swp_binding;
void ahv_swp_bridge_entry(void);
#endif
