/* SPDX-License-Identifier: MIT */
#ifndef AHV_A64_RESET_WATCHDOG_H
#define AHV_A64_RESET_WATCHDOG_H
#include <stdint.h>
/* Only after stock sync/unmount and authoritative native storage drain.
 * timer_va is an existing Device mapping of physical 01c20c00. This enables
 * the final two-second whole-system reset net; it is never a runtime petter. */
int ahv_a64_reset_watchdog_arm(uintptr_t timer_va);
#endif
