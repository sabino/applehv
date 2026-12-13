/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_SWP_BACKEND_H
#define APPLEHV_SWP_BACKEND_H

#include <stdint.h>

enum ahv_swp_access_result {
  AHV_SWP_ACCESS_OK = 0,
  AHV_SWP_ACCESS_USER_FAULT,
  AHV_SWP_ACCESS_RETRY,
  AHV_SWP_ACCESS_UNSUPPORTED
};

struct ahv_swp_critical_token { uint32_t previous_cpsr; };
struct ahv_swp_platform_ops {
  /* All callbacks and their data must be resident. enter succeeds only
   * with one CPU, stable stage-1 tables, stage-2 off and IRQ/FIQ masked.
   * Rejection must restore the incoming interrupt masks. No callback may
   * allocate, access pageable memory, enter VM or schedule. */
  int (*enter)(void *context, struct ahv_swp_critical_token *token);
  void (*leave)(void *context, const struct ahv_swp_critical_token *token);
  /* Explicitly approve the whole physical RAM access and the exact PAR
   * attributes. This is additional to the backend's Normal WB/WB check. */
  int (*allow_translation)(void *context, uint32_t user_va,
                           unsigned width, uint32_t par);
  void *context;
};

struct ahv_swp_access_receipt {
  enum ahv_swp_access_result result;
  uint32_t par_read, par_write;
  uint32_t dfsr, dfar;
  unsigned attempts;
};

/* Only aligned words or individual bytes below 0xc0000000 are supported.
 * No saved user state is touched. old_value is written only on success.
 * RETRY is a bounded exclusive failure, not a fabricated memory fault. */
enum ahv_swp_access_result ahv_swp_exchange_a53_checked(
    uint32_t user_va, uint32_t source, unsigned width, uint32_t *old_value,
    const struct ahv_swp_platform_ops *platform,
    struct ahv_swp_access_receipt *receipt);

/* Privileged A32 primitives, linked separately so host tests can substitute
 * synthetic receipts. Call only under the checked backend contract. */
uint32_t ahv_swp_mask_if(void);
void ahv_swp_restore_if(uint32_t previous_cpsr);
uint32_t ahv_swp_translate_user(uint32_t user_va, unsigned write);
int ahv_swp_exclusive(uint32_t user_va, uint32_t source, unsigned width,
                      uint32_t *old_value, unsigned *attempts);

#endif
