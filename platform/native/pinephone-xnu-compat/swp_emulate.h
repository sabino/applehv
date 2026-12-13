/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_XNU_SWP_EMULATE_H
#define APPLEHV_XNU_SWP_EMULATE_H

#include "undef_probe.h"

/* The backend must exchange one byte or one aligned word atomically with
 * respect to every user observer. It returns zero only after the store has
 * succeeded. It must enforce user write permission and resolve or report
 * faults without changing the saved exception state.
 */
typedef int (*ahv_swp_exchange)(uint32_t address, uint32_t source,
                                unsigned width, uint32_t *old_value,
                                void *context);

enum ahv_swp_result {
  AHV_SWP_UNRELATED = 0,
  AHV_SWP_EMULATED,
  AHV_SWP_CONDITION_FALSE,
  AHV_SWP_MEMORY_FAULT,
  AHV_SWP_UNPREDICTABLE
};

struct ahv_swp_receipt {
  enum ahv_swp_result result;
  uint32_t pc;
  uint32_t opcode;
  uint32_t address;
  unsigned width;
  unsigned destination_register;
};

/* AArch32 user ARM SWP/SWPB only. All register operands are captured before
 * the destination is changed. The saved PC advances only on success or a
 * failed ARM condition. Every other result leaves the saved state intact.
 */
enum ahv_swp_result ahv_try_emulate_user_swp(
    uint32_t saved[17], uintptr_t thread, ahv_undef_copyin copyin,
    ahv_swp_exchange exchange, void *context, struct ahv_swp_receipt *out);

#endif
