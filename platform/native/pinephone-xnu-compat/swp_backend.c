/* SPDX-License-Identifier: MIT */
#include "swp_backend.h"

static int normal_writeback(uint32_t par)
{
  const unsigned inner = (par >> 4) & 7u;
  const unsigned outer = (par >> 2) & 3u;
  /* Short PAR only, no supersections. Cacheability alone does not prove
   * RAM or an approved shareability pattern; the platform checks both. */
  return (par & 0x803u) == 0u && (inner == 5u || inner == 7u) &&
         (outer == 1u || outer == 3u);
}

static uint32_t fault_status(uint32_t par, unsigned write)
{
  /* ARM DDI 0406C.d B4.1.112: short PAR[6:1] = DFSR[12,10,3:0].
   * Domain is absent from PAR, hence synthetic zero; CM is zero. */
  return ((par >> 1) & 15u) | ((par & 0x20u) << 5) |
         ((par & 0x40u) << 6) | (write ? 0x800u : 0u);
}

enum ahv_swp_access_result ahv_swp_exchange_a53_checked(
    uint32_t user_va, uint32_t source, unsigned width, uint32_t *old_value,
    const struct ahv_swp_platform_ops *platform,
    struct ahv_swp_access_receipt *receipt)
{
  struct ahv_swp_access_receipt result = {
    AHV_SWP_ACCESS_UNSUPPORTED, 0u, 0u, 0u, 0u, 0u
  };
  struct ahv_swp_critical_token token;
  uint32_t par;
  if (old_value == 0 || platform == 0 || platform->enter == 0 ||
      platform->leave == 0 || platform->allow_translation == 0 ||
      (width != 1u && width != 4u) || user_va >= 0xc0000000u ||
      (width == 4u && (user_va & 3u) != 0u))
    goto done;
  if (platform->enter(platform->context, &token) != 0)
    goto done;

  result.par_read = par = ahv_swp_translate_user(user_va, 0u);
  if ((par & 0x800u) != 0u) goto leave;
  if ((par & 1u) != 0u)
    {
      result.result = AHV_SWP_ACCESS_USER_FAULT;
      result.dfsr = fault_status(par, 0u);
      result.dfar = user_va;
      goto leave;
    }
  if (!normal_writeback(par) ||
      !platform->allow_translation(platform->context, user_va, width, par))
    goto leave;

  result.par_write = par = ahv_swp_translate_user(user_va, 1u);
  if ((par & 0x800u) != 0u) goto leave;
  if ((par & 1u) != 0u)
    {
      result.result = AHV_SWP_ACCESS_USER_FAULT;
      result.dfsr = fault_status(par, 1u);
      result.dfar = user_va;
      goto leave;
    }
  /* A stable regime must resolve both checks to the same page/attributes.
   * There is no alternate physical or privileged alias for the exchange. */
  if (par != result.par_read || !normal_writeback(par) ||
      !platform->allow_translation(platform->context, user_va, width, par))
    goto leave;
  result.result = ahv_swp_exclusive(user_va, source, width, old_value,
                                   &result.attempts) == 0
                      ? AHV_SWP_ACCESS_OK : AHV_SWP_ACCESS_RETRY;
leave:
  platform->leave(platform->context, &token);
done:
  if (receipt != 0) *receipt = result;
  return result.result;
}
