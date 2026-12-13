/* SPDX-License-Identifier: MIT; original synthetic backend/bridge checks. */
#include "swp_bridge.h"
#include "swp_platform_a53.h"
#include <assert.h>
#include <string.h>

static uint32_t par[2], opcode, memory, masks, expected_masks;
static unsigned enters, leaves, translations, exchanges;
static int deny_enter, deny_ram, force_retry, fetch_fail;
static AhvA53RuntimeSample runtime;

uint32_t ahv_swp_mask_if(void)
{ uint32_t old = masks; masks |= 0xc0u; return old; }
void ahv_swp_restore_if(uint32_t value) { masks = (masks & ~0xc0u) | (value & 0xc0u); }
void ahv_a53_read_runtime_sample(AhvA53RuntimeSample *out) { *out = runtime; }
uint32_t ahv_swp_translate_user(uint32_t va, unsigned write)
{
  assert(va < 0xc0000000u && write < 2u && masks == 0xc0u);
  assert(write == translations++);
  return par[write];
}
int ahv_swp_exclusive(uint32_t va, uint32_t source, unsigned width,
                      uint32_t *old, unsigned *attempts)
{
  assert(masks == 0xc0u && translations == 2u && leaves == 0u);
  assert(va == 0x1000u || va == 0x1003u);
  ++exchanges;
  *attempts = force_retry ? 16u : 1u;
  if (force_retry) return 1;
  *old = width == 1u ? memory & 255u : memory;
  memory = width == 1u ? (memory & ~255u) | (source & 255u) : source;
  return 0;
}
static int enter(void *ctx, struct ahv_swp_critical_token *token)
{
  (void)ctx;
  ++enters;
  if (deny_enter) return -1;
  token->previous_cpsr = ahv_swp_mask_if();
  return 0;
}
static void leave(void *ctx, const struct ahv_swp_critical_token *token)
{ (void)ctx; ++leaves; ahv_swp_restore_if(token->previous_cpsr); }
static int allow(void *ctx, uint32_t va, unsigned width, uint32_t value)
{ (void)ctx; (void)va; (void)width; (void)value; assert(masks == 0xc0u); return !deny_ram; }
static uintptr_t thread(void) { return 0x1234u; }
static int copyin(const void *user, void *out, uint32_t length)
{
  assert((uintptr_t)user == 0x2000u && length == 4u);
  assert(masks == expected_masks);
  if (fetch_fail) return 14;
  memcpy(out, &opcode, 4);
  return 0;
}
static void undef(uint32_t *saved, uintptr_t arg) { (void)saved; (void)arg; assert(0); }
static void abort_stub(uint32_t *saved, uint32_t type) { (void)saved; (void)type; assert(0); }
static const struct ahv_swp_kernel_ops kernel = { thread, copyin, undef, abort_stub };
static const struct ahv_swp_platform_ops platform = { enter, leave, allow, 0 };
static const struct ahv_swp_binding binding = { &kernel, &platform };

static void reset(uint32_t saved[20])
{
  for (unsigned i = 0; i != 20u; ++i) saved[i] = 0x11110000u + i;
  saved[0] = 0x1000u; saved[1] = 0xabcd1234u;
  saved[15] = 0x2000u; saved[16] = 0xa0000010u;
  par[0] = par[1] = 0x405000fcu;
  opcode = 0xe1002091u; memory = 0x12345678u;
  masks = expected_masks = 0u;
  enters = leaves = translations = exchanges = 0u;
  deny_enter = deny_ram = force_retry = fetch_fail = 0;
}
static void unchanged(const uint32_t *saved, const uint32_t *before)
{ assert(memcmp(saved, before, 20u * sizeof(uint32_t)) == 0); }

int main(void)
{
  uint32_t saved[20], before[20];
  struct ahv_swp_access_receipt receipt;
  for (unsigned byte = 0u; byte != 2u; ++byte)
    for (unsigned mask = 0u; mask != 4u; ++mask)
      {
        reset(saved); masks = expected_masks = mask << 6;
        if (byte) { opcode |= 1u << 22; saved[0] += 3u; }
        memcpy(before, saved, sizeof(saved));
        assert(ahv_swp_dispatch(saved, &binding) == AHV_SWP_BRIDGE_USER_RETURN);
        before[2] = byte ? 0x78u : 0x12345678u; before[15] += 4u;
        unchanged(saved, before);
        assert(memory == (byte ? 0x12345634u : 0xabcd1234u));
        assert(enters == 1u && leaves == 1u && exchanges == 1u && masks == expected_masks);
      }
  /* Every short-PAR fault bit, both read and write checks: exact status,
   * original FAR, unchanged 17-word register prefix and untouched spare. */
  for (unsigned write = 0u; write != 2u; ++write)
    for (unsigned fs = 0u; fs != 64u; ++fs)
      {
        reset(saved); memcpy(before, saved, sizeof(saved));
        par[write] = (fs << 1) | 1u;
        assert(ahv_swp_dispatch(saved, &binding) == AHV_SWP_BRIDGE_USER_DATA_ABORT);
        before[17] = (fs & 15u) | ((fs & 16u) << 6) |
                     ((fs & 32u) << 7) | (write << 11);
        before[18] = saved[0]; unchanged(saved, before);
        assert(!exchanges && leaves == 1u && translations == write + 1u && !masks);
      }
  reset(saved); force_retry = 1; memcpy(before, saved, sizeof(saved));
  assert(ahv_swp_dispatch(saved, &binding) == AHV_SWP_BRIDGE_USER_RETURN);
  unchanged(saved, before); assert(memory == 0x12345678u && !masks);
  reset(saved); force_retry = 1;
  uint32_t old = 0xdeadbeefu;
  assert(ahv_swp_exchange_a53_checked(0x1000u, 3u, 4u, &old, &platform,
                                     &receipt) == AHV_SWP_ACCESS_RETRY);
  assert(old == 0xdeadbeefu && receipt.attempts == 16u);

  /* Unsupported attributes / altered translations never reach exclusives. */
  const uint32_t bad_par[] = { 0x405008fcu, 0x405000feu, 0x40500080u,
                              0x405000c0u, 0x405000d8u, 0x405000e4u };
  for (unsigned i = 0u; i != sizeof(bad_par) / sizeof(*bad_par); ++i)
    {
      reset(saved); par[0] = bad_par[i]; memcpy(before, saved, sizeof(saved));
      assert(ahv_swp_dispatch(saved, &binding) == AHV_SWP_BRIDGE_STOCK_UNDEF);
      unchanged(saved, before); assert(!exchanges && !masks && leaves == 1u);
    }
  for (unsigned variant = 0u; variant != 7u; ++variant)
    {
      reset(saved);
      if (variant == 0u) deny_enter = 1;
      if (variant == 1u) deny_ram = 1;
      if (variant == 2u) par[1] += 4096u;
      if (variant == 3u) fetch_fail = 1;
      if (variant == 4u) saved[0] += 1u;
      if (variant == 5u) saved[0] = 0xc0000000u;
      if (variant == 6u) opcode = 0xed2d8b10u;
      memcpy(before, saved, sizeof(saved));
      assert(ahv_swp_dispatch(saved, &binding) == AHV_SWP_BRIDGE_STOCK_UNDEF);
      unchanged(saved, before); assert(!exchanges && !masks);
    }
  reset(saved); opcode &= 0x0fffffffu; /* EQ, saved Z clear. */
  memcpy(before, saved, sizeof(saved)); before[15] += 4u;
  assert(ahv_swp_dispatch(saved, &binding) == AHV_SWP_BRIDGE_USER_RETURN);
  unchanged(saved, before); assert(!enters && !translations && !exchanges);

  /* Actual A53 platform policy: exact RAM bounds/attributes and fail-closed
   * runtime changes. Lifecycle uses the original library, not a gate stub. */
  AhvA53Lifecycle life;
  AhvA53Policy policy = { 1u, 1u, 0u, 0x7fu };
  AhvA53EntrySample entry = { 0x410fd034u, 0x80000000u, 0x1d3u,
    0x00c50838u, 0x84448004u, 0x0a200023u, 2u, 0x40510000u,
    0u, 0u, 0u, AHV_A53_EL2_RECEIPT_MAGIC };
  assert(ahv_a53_lifecycle_init(&life, &policy, &entry) == AHV_A53_OK);
  struct ahv_swp_ram_region ram[] = { { 0x40500000u, 4096u, 0xfcu } };
  struct ahv_swp_a53_context ctx = { &life, ram, 1u };
  struct ahv_swp_critical_token token;
  runtime = (AhvA53RuntimeSample){ entry.midr, entry.mpidr, 0x00c5183du, 2u };
  masks = 0u;
  assert(!ahv_swp_a53_enter(&ctx, &token) && masks == 0xc0u);
  ahv_swp_a53_leave(&ctx, &token); assert(!masks);
  runtime.ttbcr = 0u;
  assert(ahv_swp_a53_enter(&ctx, &token) != 0 && !masks);
  runtime.ttbcr = 2u; life.policy.online_cpus = 2u;
  assert(ahv_swp_a53_enter(&ctx, &token) != 0 && !masks);
  assert(ahv_swp_a53_allow_translation(&ctx, 0x1ffcu, 4u, 0x405000fcu));
  assert(!ahv_swp_a53_allow_translation(&ctx, 0x1ffdu, 4u, 0x405000fcu));
  assert(!ahv_swp_a53_allow_translation(&ctx, 0x1000u, 1u, 0x405010fcu));
  assert(!ahv_swp_a53_allow_translation(&ctx, 0x1000u, 1u, 0x4050007cu));
  ram[0].physical_start = 0xfffff000u; ram[0].size = 0x2000u;
  assert(!ahv_swp_a53_allow_translation(&ctx, 0x1000u, 1u, 0xfffffffcu));
  return 0;
}
