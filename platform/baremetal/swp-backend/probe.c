/* SPDX-License-Identifier: MIT; original QEMU-only memory/VM model. */
#include "swp_bridge.h"
#include "swp_platform_a53.h"
#include <stddef.h>

#define TABLE ((volatile uint32_t *)0x40400000u)
#define WORD(pa) (*(volatile uint32_t *)(uintptr_t)(pa))
#define DATA 0x40500000u
#define SHARED 0x40600000u
#define PRIVATE 0x40700000u

void probe_enable_mmu(uint32_t table);
void probe_sync_tables(volatile uint32_t *descriptor);
uint32_t probe_read_cpsr(void);
void probe_call_bridge(uint32_t saved[20], unsigned misalign);

static AhvA53Lifecycle lifecycle;
static const struct ahv_swp_ram_region ram[] = {
  { DATA, 0x300000u, 0x2fcu }
};
static struct ahv_swp_a53_context context = { &lifecycle, ram, 1u };
static const struct ahv_swp_platform_ops platform = {
  ahv_swp_a53_enter, ahv_swp_a53_leave, ahv_swp_a53_allow_translation, &context
};
static uint32_t incoming[20], incoming_masks;
static unsigned traps, aborts, fallbacks, cow_faults, last_case;
static unsigned fixture_attributes_enabled;
static const uint32_t false_condition_opcode = 0x01002091u; /* SWPEQ */

void *memcpy(void *destination, const void *source, size_t length)
{
  unsigned char *d = destination; const unsigned char *s = source;
  for (size_t i = 0; i < length; ++i) d[i] = s[i];
  return destination;
}
void __aeabi_memcpy(void *d, const void *s, size_t n) { (void)memcpy(d, s, n); }
void __aeabi_memcpy4(void *d, const void *s, size_t n) { (void)memcpy(d, s, n); }

static void print(const char *message)
{
  volatile uint32_t *uart = (volatile uint32_t *)0x09000000u;
  while (*message) *uart = (unsigned char)*message++;
}
static void hex(const char *key, uint32_t value)
{
  const char digits[] = "0123456789abcdef";
  char buffer[10];
  for (unsigned i = 0; i != 8u; ++i) buffer[i] = digits[(value >> (28u - 4u * i)) & 15u];
  buffer[8] = '\n'; buffer[9] = 0; print(key); print(buffer);
}
_Noreturn void probe_fail(const char *where)
{
  print("SWP_BACKEND_FAIL="); print(where); print("\n");
  for (;;) __asm__ volatile("wfi");
}
static void require(int test, const char *where) { if (!test) probe_fail(where); }
static void equal(const uint32_t *left, const uint32_t *right, unsigned words,
                  const char *where)
{ for (unsigned i = 0; i != words; ++i) require(left[i] == right[i], where); }

uint32_t __real_ahv_swp_translate_user(uint32_t user_va, unsigned write);
uint32_t __wrap_ahv_swp_translate_user(uint32_t user_va, unsigned write)
{
  const uint32_t raw = __real_ahv_swp_translate_user(user_va, write);
  if (!fixture_attributes_enabled || (raw & 0xfffu) != 0x200u)
    return raw;
  /* QEMU's short-PAR path omits memory attributes. For this original
   * fixture only, supplement successful raw PA+NS from our own exact
   * section descriptors. Hardware permission failures are NEVER altered.
   * No production object is changed and no firmware descriptor is read. */
  const uint32_t descriptor = TABLE[user_va >> 20];
  const uint32_t expected_page = (descriptor & 0xfff00000u) |
                                 (user_va & 0x000ff000u);
  if ((descriptor & 0x40003u) != 2u ||
      (raw & 0xfffff000u) != expected_page) return raw;
  if ((descriptor & 0x1700cu) == 0x1000cu)
    return raw | 0xfcu; /* Normal WB, WB, shared; synthetic PAR attributes. */
  return raw;
}
static uintptr_t current_thread(void) { return 0x1234u; }
static int copyin(const void *user, void *destination, uint32_t length)
{
  const uintptr_t pc = (uintptr_t)user;
  require(length == 4u && pc >= 0x40200000u && pc < 0x40300000u, "COPYIN_RANGE");
  require((probe_read_cpsr() & 0xc0u) == incoming_masks, "FETCH_MASKS");
  (void)memcpy(destination, user, length); return 0;
}
static void stock_undef(uint32_t saved[20], uintptr_t argument)
{
  require(argument == 0x66u, "UNDEF_ARGUMENT");
  require((probe_read_cpsr() & 0xc0u) == incoming_masks, "UNDEF_MASKS");
  equal(saved, incoming, 20u, "UNDEF_FRAME");
  require(saved[10] == 7u || saved[10] == 8u, "UNEXPECTED_UNDEF_FALLBACK");
  ++fallbacks;
  /* Original test OS terminates just this case, not a production action. */
  saved[15] += 4u;
}
static void stock_abort(uint32_t saved[20], uint32_t type)
{
  require(type == 4u && (probe_read_cpsr() & 0xc0u) == incoming_masks,
          "ABORT_ARGUMENT_OR_MASKS");
  equal(saved, incoming, 17u, "ABORT_REGISTERS");
  require(saved[18] == incoming[0] && saved[19] == incoming[19], "ABORT_FAR");
  ++aborts;
  if (saved[10] == 3u)
    {
      require(!cow_faults && saved[17] == 0x80du, "COW_PERMISSION");
      require(WORD(SHARED) == 0x55667788u && WORD(PRIVATE) == 0u,
              "COW_UNTOUCHED_BACKING");
      /* A small original model of the OS fault action, outside the backend:
       * copy to a different page, publish a writable mapping, retry same PC. */
      WORD(PRIVATE) = WORD(SHARED);
      TABLE[0x101] = PRIVATE | 0x10c0eu;
      probe_sync_tables(&TABLE[0x101]);
      ++cow_faults;
      return;
    }
  require((saved[10] == 4u && saved[17] == 0x80du) ||
          (saved[10] == 5u && saved[17] == 0x5u) ||
          (saved[10] == 6u && saved[17] == 0xdu), "FAULT_STATUS");
  saved[15] += 4u; /* Original test OS terminates the faulting case. */
}
static const struct ahv_swp_kernel_ops kernel = {
  current_thread, copyin, stock_undef, stock_abort
};
const struct ahv_swp_binding ahv_swp_binding = { &kernel, &platform };

void probe_main(void)
{
  AhvA53EntrySample *entry = (AhvA53EntrySample *)0x40300000u;
  AhvA53RuntimeSample runtime;
  struct ahv_swp_access_receipt receipt;
  uint32_t old = 0xdeadbeefu;
  require(ahv_a53_cold_prepare() == 0, "COLD_PREPARE");
  ahv_a53_read_entry_sample(entry);
  AhvA53Policy policy = { 1u, 1u, entry->mpidr & 0xffffffu, 0x7fu };
  require(ahv_a53_lifecycle_init(&lifecycle, &policy, entry) == AHV_A53_OK,
          "LIFECYCLE_INIT");
  hex("MIDR=", entry->midr); hex("HCR=", entry->hcr_el2);
  hex("CPTR=", entry->cptr_el2); hex("HSTR=", entry->hstr_el2);
  for (unsigned i = 0; i != 4096u; ++i) TABLE[i] = 0;
  for (unsigned i = 0x400u; i != 0x408u; ++i) TABLE[i] = (i << 20) | 0x10c0eu;
  TABLE[0x90] = 0x09000c02u;
  TABLE[0x100] = DATA | 0x10c0eu;
  TABLE[0x101] = TABLE[0x102] = SHARED | 0x1080eu; /* user read only */
  TABLE[0x104] = PRIVATE | 0x1040eu; /* kernel only */
  TABLE[0x105] = 0x40800c02u; /* Device attribute, no access performed */
  TABLE[0x106] = 0x40110c0eu; /* RAM excluded from the exchange whitelist */
  WORD(DATA) = 0x12345678u; WORD(SHARED) = 0x55667788u; WORD(PRIVATE) = 0;
  probe_enable_mmu(0x40400000u);
  ahv_a53_read_runtime_sample(&runtime);
  require(ahv_a53_runtime_eligible(&lifecycle, &runtime) == AHV_A53_OK,
          "RUNTIME_ELIGIBILITY");
  hex("SCTLR=", runtime.sctlr); hex("TTBCR=", runtime.ttbcr);
  hex("PAR_RW=", __real_ahv_swp_translate_user(0x10000000u, 0u));
  hex("PAR_RO_WRITE=", __real_ahv_swp_translate_user(0x10200000u, 1u));
  hex("PAR_UNMAPPED=", __real_ahv_swp_translate_user(0x10300000u, 0u));
  require(ahv_swp_exchange_a53_checked(0x10000000u, 1u, 4u, &old, &platform,
                                      &receipt) == AHV_SWP_ACCESS_UNSUPPORTED &&
          old == 0xdeadbeefu && !receipt.attempts && WORD(DATA) == 0x12345678u,
          "RAW_PAR_MUST_REJECT");
  print("RAW_PAR_REJECTED_PASS\n");
  fixture_attributes_enabled = 1u;
  lifecycle.policy.online_cpus = 2u;
  require(ahv_swp_exchange_a53_checked(0x10000000u, 1u, 4u, &old, &platform,
                                      &receipt) == AHV_SWP_ACCESS_UNSUPPORTED,
          "CPU_COUNT_GATE");
  require(old == 0xdeadbeefu && !receipt.attempts && WORD(DATA) == 0x12345678u,
          "GATE_NO_EXCHANGE");
  /* A condition-false decode must advance without needing the rejected
   * platform. This is a synthetic saved frame; the CPU naturally skips a
   * condition-false instruction before generating an undefined exception. */
  uint32_t saved[20], before[20];
  for (unsigned i = 0; i != 20u; ++i) saved[i] = i;
  saved[0] = 0x10000000u;
  saved[15] = (uint32_t)(uintptr_t)&false_condition_opcode;
  saved[16] = 0x10u;
  (void)memcpy(before, saved, sizeof(before)); before[15] += 4u;
  incoming_masks = probe_read_cpsr() & 0xc0u;
  require(ahv_swp_dispatch(saved, &ahv_swp_binding) == AHV_SWP_BRIDGE_USER_RETURN,
          "FALSE_CONDITION_ACTION");
  equal(saved, before, 20u, "FALSE_CONDITION_FRAME");
  require(WORD(DATA) == 0x12345678u, "FALSE_CONDITION_MEMORY");
  lifecycle.policy.online_cpus = 1u;
  print("RUNTIME_GATE_PASS\nFALSE_CONDITION_PASS\n");
}

void probe_undefined(uint32_t saved[20])
{
  uint32_t expected[20];
  require((saved[16] & 0x3fu) == 0x10u, "USER_ARM_ONLY");
  require(saved[10] >= 1u && saved[10] <= 8u, "CASE_NUMBER");
  if (WORD(saved[15]) == 0xe7f001f0u)
    saved[15] += 4u; /* Declared fixture-only SWP exception-frame adapter. */
  ++traps; last_case = saved[10];
  (void)memcpy(incoming, saved, sizeof(incoming));
  (void)memcpy(expected, saved, sizeof(expected));
  incoming_masks = probe_read_cpsr() & 0xc0u;
  probe_call_bridge(saved, traps & 1u);
  require((probe_read_cpsr() & 0xc0u) == incoming_masks, "RETURN_MASKS");
#ifdef AHV_SWP_PROBE_FORCE_RETRY
  equal(saved, expected, 20u, "RETRY_FRAME");
  require(WORD(DATA) == 0x12345678u && !aborts && !fallbacks, "RETRY_MEMORY");
  /* Leave the unchanged-PC retry loop only in this original harness. */
  saved[15] += 4u;
#else
  if (last_case == 1u || last_case == 2u || (last_case == 3u && traps == 4u))
    {
      expected[2] = last_case == 1u ? 0x12345678u :
                    last_case == 2u ? 0xabu : 0x55667788u;
      expected[15] += 4u;
      equal(saved, expected, 20u, "SUCCESS_FRAME");
    }
  else if (last_case == 3u)
    {
      expected[17] = 0x80du; expected[18] = expected[0];
      equal(saved, expected, 20u, "COW_RETRY_FRAME");
      saved[15] -= 4u; /* Retry the original UDF fixture, not QEMU's SWP. */
    }
  else if (last_case >= 4u && last_case <= 6u)
    {
      expected[17] = last_case == 4u ? 0x80du : last_case == 5u ? 5u : 13u;
      expected[18] = expected[0]; expected[15] += 4u;
      equal(saved, expected, 20u, "FAULT_RETURN_FRAME");
    }
  else
    {
      expected[15] += 4u;
      equal(saved, expected, 20u, "FALLBACK_RETURN_FRAME");
    }
#endif
}

_Noreturn void probe_finish(void)
{
#ifdef AHV_SWP_PROBE_FORCE_RETRY
  struct ahv_swp_access_receipt receipt;
  uint32_t old = 0xfeedbeefu;
  require(traps == 2u && last_case == 2u, "RETRY_TRAP_COUNT");
  require(ahv_swp_exchange_a53_checked(0x10000000u, 1u, 4u, &old, &platform,
                                      &receipt) == AHV_SWP_ACCESS_RETRY &&
          receipt.attempts == 16u && old == 0xfeedbeefu, "RETRY_BOUND");
  require(ahv_swp_exchange_a53_checked(0x10000003u, 1u, 1u, &old, &platform,
                                      &receipt) == AHV_SWP_ACCESS_RETRY &&
          receipt.attempts == 16u && old == 0xfeedbeefu, "BYTE_RETRY_BOUND");
  print("BOUNDED_RETRY_FRAME_PASS\n");
#else
  require(traps == 9u && aborts == 4u && fallbacks == 2u && cow_faults == 1u,
          "FINAL_COUNTS");
  require(WORD(DATA) == 0x12cdef12u && WORD(SHARED) == 0x55667788u &&
          WORD(PRIVATE) == 0xabcdef12u, "FINAL_MEMORY");
  print("WORD_BYTE_EXCHANGE_PASS\n");
  print("READONLY_UNMAPPED_KERNEL_FAULT_PASS\n");
  print("COW_OUTSIDE_CRITICAL_RETRY_PASS\n");
  print("ATTRIBUTES_RAM_FALLBACK_PASS\n");
#endif
  print("FRAME_MASKS_BRIDGE_ABI_PASS\n");
  print("SYNTHETIC_SWP_TRAP_AND_PAR_ATTRIBUTES\n");
  print("SWP_BACKEND_CPU_PASS\n");
  print("QEMU_TCG_ONLY_NO_APPLE_NO_PHYSICAL_EXECUTION\n");
  for (;;) __asm__ volatile("wfi");
}
