/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_XNU_UNDEF_PROBE_H
#define APPLEHV_XNU_UNDEF_PROBE_H

#include <stdint.h>

/* The 4A102 ARM exception frame saves r0..r12, user SP/LR, PC and CPSR. */
enum { AHV_XNU_SAVED_PC = 15, AHV_XNU_SAVED_CPSR = 16 };

enum ahv_undef_kind {
  AHV_UNDEF_IGNORED = 0,
  AHV_UNDEF_USER_ARM_OTHER,
  AHV_UNDEF_USER_ARM_SWP,
  AHV_UNDEF_USER_THUMB,
  AHV_UNDEF_USER_COPY_FAILED
};

struct ahv_undef_receipt {
  uint32_t pc;
  uint32_t cpsr;
  uint32_t opcode;
  uint32_t r0;
  uint32_t r1;
  uint32_t r2;
  uintptr_t thread;
  enum ahv_undef_kind kind;
};

typedef int (*ahv_undef_copyin)(uint32_t user_address, void *destination,
                                uint32_t length, void *context);

/* Observation only: never edits the saved state or emulates an instruction.
 * copyin must recover from an unmapped user PC and return zero on success.
 */
enum ahv_undef_kind ahv_capture_user_undef(
    const uint32_t saved[17], uintptr_t thread, ahv_undef_copyin copyin,
    void *context, struct ahv_undef_receipt *out);

#endif
