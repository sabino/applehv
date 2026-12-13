/* SPDX-License-Identifier: MIT */
#include "undef_probe.h"

enum ahv_undef_kind ahv_capture_user_undef(
    const uint32_t saved[17], uintptr_t thread, ahv_undef_copyin copyin,
    void *context, struct ahv_undef_receipt *out)
{
  uint32_t pc;
  uint32_t cpsr;
  uint32_t opcode = 0;

  if (saved == 0 || copyin == 0 || out == 0)
    {
      return AHV_UNDEF_IGNORED;
    }
  pc = saved[AHV_XNU_SAVED_PC];
  cpsr = saved[AHV_XNU_SAVED_CPSR];
  out->pc = pc;
  out->cpsr = cpsr;
  out->opcode = 0;
  out->r0 = saved[0];
  out->r1 = saved[1];
  out->r2 = saved[2];
  out->thread = thread;
  out->kind = AHV_UNDEF_IGNORED;

  /* User mode only. Kernel undefined instructions belong to the original
   * exception path and must not trigger a user-memory read here. */
  if ((cpsr & 0x1fu) != 0x10u || pc >= 0xc0000000u)
    {
      return out->kind;
    }
  if ((cpsr & 0x20u) != 0u)
    {
      out->kind = AHV_UNDEF_USER_THUMB;
      return out->kind;
    }
  if ((pc & 3u) != 0u || copyin(pc, &opcode, sizeof(opcode), context) != 0)
    {
      out->kind = AHV_UNDEF_USER_COPY_FAILED;
      return out->kind;
    }
  out->opcode = opcode;
  /* ARM SWP and SWPB share this encoding; bit 22 selects byte width. */
  out->kind = (opcode & 0x0fb00ff0u) == 0x01000090u
                  ? AHV_UNDEF_USER_ARM_SWP : AHV_UNDEF_USER_ARM_OTHER;
  return out->kind;
}
