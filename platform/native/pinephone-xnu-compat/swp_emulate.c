/* SPDX-License-Identifier: MIT */
#include "swp_emulate.h"

static int condition_passed(unsigned condition, uint32_t psr)
{
  const int n = !!(psr & (1u << 31));
  const int z = !!(psr & (1u << 30));
  const int c = !!(psr & (1u << 29));
  const int v = !!(psr & (1u << 28));
  switch (condition)
    {
    case 0: return z;
    case 1: return !z;
    case 2: return c;
    case 3: return !c;
    case 4: return n;
    case 5: return !n;
    case 6: return v;
    case 7: return !v;
    case 8: return c && !z;
    case 9: return !c || z;
    case 10: return n == v;
    case 11: return n != v;
    case 12: return !z && n == v;
    case 13: return z || n != v;
    case 14: return 1;
    default: return 0;
    }
}

enum ahv_swp_result ahv_try_emulate_user_swp(
    uint32_t saved[17], uintptr_t thread, ahv_undef_copyin copyin,
    ahv_swp_exchange exchange, void *context, struct ahv_swp_receipt *out)
{
  struct ahv_undef_receipt undef;
  uint32_t opcode, address, source, old_value = 0;
  unsigned rn, rd, rm, width, condition;
  enum ahv_undef_kind kind;

  if (out != 0)
    {
      out->result = AHV_SWP_UNRELATED;
      out->pc = 0;
      out->opcode = 0;
      out->address = 0;
      out->width = 0;
      out->destination_register = 0;
    }
  if (saved == 0 || copyin == 0 || exchange == 0)
    return AHV_SWP_UNRELATED;

  kind = ahv_capture_user_undef(saved, thread, copyin, context, &undef);
  if (kind != AHV_UNDEF_USER_ARM_SWP)
    return AHV_SWP_UNRELATED;
  opcode = undef.opcode;
  condition = opcode >> 28;
  rn = (opcode >> 16) & 15u;
  rd = (opcode >> 12) & 15u;
  rm = opcode & 15u;
  width = (opcode & (1u << 22)) ? 1u : 4u;
  if (out != 0)
    {
      out->pc = undef.pc;
      out->opcode = opcode;
      out->width = width;
      out->destination_register = rd;
    }

  /* PC operands and condition 0xf are architecturally unpredictable or
   * reserved. Leave them for the original undefined-instruction path. */
  if (condition == 15u || rn == 15u || rd == 15u || rm == 15u)
    {
      if (out != 0) out->result = AHV_SWP_UNPREDICTABLE;
      return AHV_SWP_UNPREDICTABLE;
    }
  if (!condition_passed(condition, saved[AHV_XNU_SAVED_CPSR]))
    {
      saved[AHV_XNU_SAVED_PC] += 4u;
      if (out != 0) out->result = AHV_SWP_CONDITION_FALSE;
      return AHV_SWP_CONDITION_FALSE;
    }

  /* Capture aliases before writing Rd. SWPB stores only the low byte and
   * zero-extends the returned byte. */
  address = saved[rn];
  source = saved[rm];
  if (out != 0) out->address = address;
  if (address >= 0xc0000000u || (width == 4u && (address & 3u)))
    {
      if (out != 0) out->result = AHV_SWP_MEMORY_FAULT;
      return AHV_SWP_MEMORY_FAULT;
    }
  if (width == 1u) source &= 0xffu;
  if (exchange(address, source, width, &old_value, context) != 0)
    {
      if (out != 0) out->result = AHV_SWP_MEMORY_FAULT;
      return AHV_SWP_MEMORY_FAULT;
    }
  saved[rd] = width == 1u ? old_value & 0xffu : old_value;
  saved[AHV_XNU_SAVED_PC] += 4u;
  if (out != 0) out->result = AHV_SWP_EMULATED;
  return AHV_SWP_EMULATED;
}
