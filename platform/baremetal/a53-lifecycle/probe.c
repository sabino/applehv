/* SPDX-License-Identifier: MIT; original QEMU-only fixture, no Apple input. */
#include "layout.h"
#include "lifecycle.h"
#include "cache_enabled_a32.h"
#include "short_descriptor_a32.h"
#include <stdint.h>

static volatile uint32_t *const uart = (volatile uint32_t *)0x09000000u;
static ProbeMail *const mail = (ProbeMail *)PROBE_MAIL;
static AhvA53Lifecycle state;
static AhvA53RuntimeSample runtime;
extern int probe_preserved_abi(void (*entry)(void));
extern int probe_guard(void (*entry)(void));
extern int probe_reset(uint32_t watchdog_sink);

static void line(const char *message)
{
  while (*message != '\0') { *uart = (unsigned char)*message++; }
  *uart = '\n';
}

_Noreturn void probe_fail(void)
{
  line("A53_LIFECYCLE_FAIL");
  for (;;) { __asm__ volatile("nop"); }
}

static void require(int condition) { if (!condition) { probe_fail(); } }

static uint32_t sctlr(void)
{
  uint32_t value;
  __asm__ volatile("mrc p15,0,%0,c1,c0,0" : "=r"(value));
  return value;
}

static void tables(uint32_t address)
{
  volatile uint32_t *table = (volatile uint32_t *)address;
  for (unsigned i = 0; i != 4096; ++i) { table[i] = 0; }
  for (unsigned i = 0x400; i != 0x408; ++i) {
    table[i] = (i << 20) | 0x10c0eu; /* Normal WB, domain0, AP=11. */
  }
  table[0x90] = 0x09000c02u;        /* PL011 Device section. */
}

static void cache_expected(uint32_t *count, uint32_t *operand_xor,
                           uint32_t *operand_sum)
{
  uint32_t clidr, original;
  *count = *operand_xor = *operand_sum = 0;
  __asm__ volatile("mrc p15,1,%0,c0,c0,1" : "=r"(clidr));
  __asm__ volatile("mrc p15,2,%0,c0,c0,0" : "=r"(original));
  unsigned levels = (clidr >> 24) & 7u;
  for (unsigned level = 0; level != levels; ++level) {
    unsigned type = (clidr >> (level * 3)) & 7u;
    if (type < 2 || type > 4) { continue; }
    uint32_t selector = level * 2, ccsidr;
    __asm__ volatile("mcr p15,2,%0,c0,c0,0\nisb" :: "r"(selector) : "memory");
    __asm__ volatile("mrc p15,1,%0,c0,c0,0" : "=r"(ccsidr));
    unsigned ways = ((ccsidr >> 3) & 1023u) + 1;
    unsigned sets = ((ccsidr >> 13) & 32767u) + 1;
    unsigned line_shift = (ccsidr & 7u) + 4;
    unsigned way_shift = ways == 1 ? 0 : (unsigned)__builtin_clz(ways - 1);
    for (unsigned way = 0; way != ways; ++way) {
      for (unsigned set = 0; set != sets; ++set) {
        uint32_t operand = selector | (set << line_shift) | (way << way_shift);
        ++*count; *operand_xor ^= operand; *operand_sum += operand;
      }
    }
  }
  __asm__ volatile("mcr p15,2,%0,c0,c0,0\nisb" :: "r"(original) : "memory");
}

static void reset_cache_counts(void)
{
  mail->count = mail->operand_xor = mail->operand_sum = 0;
  mail->clean_count = mail->invalidate_count = 0;
}

void probe_main(void)
{
  AhvA53EntrySample *const sample = (AhvA53EntrySample *)PROBE_SAMPLE;
  AhvA53Policy policy = {AHV_A53_LIFECYCLE_VERSION, 1, 0,
                         AHV_A53_REQUIRED_ATTESTATIONS};
  for (unsigned i = 0; i != sizeof(*mail) / 4; ++i) {
    ((volatile uint32_t *)mail)[i] = 0;
  }
  require(ahv_a53_cold_prepare() == 0);
  ahv_a53_read_entry_sample(sample);
  policy.boot_affinity = sample->mpidr & 0xffffffu;
  require(ahv_a53_lifecycle_init(&state, &policy, sample) == AHV_A53_OK);
  uint32_t port = 0xffffffffu;
  require(ahv_a53_legacy_port_state(&state, &port) == AHV_A53_OK && port == 0);
  require(sample->el2_receipt_magic == AHV_A53_EL2_RECEIPT_MAGIC);
  line("COLD_POLICY_ACTUAL_EL2_RECEIPT_PASS");

  tables(PROBE_TABLE_A); tables(PROBE_TABLE_B);
  require(ahv_a53_switch_short_descriptor_tables(PROBE_TABLE_A, PROBE_TABLE_A) == 0);
  uint32_t before = sctlr();
  require(ahv_a53_enable_short_descriptor_mmu(AHV_A53_SCTLR_REQUIRED | 2u) == -1);
  require(sctlr() == before);
  require(ahv_a53_enable_short_descriptor_mmu(AHV_A53_SCTLR_REQUIRED) == 0);
  require(sctlr() == AHV_A53_SCTLR_REQUIRED);
  require(ahv_a53_switch_short_descriptor_tables(PROBE_TABLE_B, PROBE_TABLE_B) == 0);
  uint32_t first, second;
  __asm__ volatile("mrc p15,0,%0,c2,c0,0\nmrc p15,0,%1,c2,c0,1"
                   : "=r"(first), "=r"(second));
  require(first == PROBE_TABLE_B && second == PROBE_TABLE_B);
  require(ahv_a53_switch_short_descriptor_tables(PROBE_TABLE_A + 4, PROBE_TABLE_A) == -1);
  __asm__ volatile("mrc p15,0,%0,c2,c0,0\nmrc p15,0,%1,c2,c0,1"
                   : "=r"(first), "=r"(second));
  require(first == PROBE_TABLE_B && second == PROBE_TABLE_B);
  require(ahv_a53_cold_prepare() == -1);
  ahv_a53_read_runtime_sample(&runtime);
  require(ahv_a53_runtime_eligible(&state, &runtime) == AHV_A53_OK);
  runtime.sctlr |= 1u << 29;
  require(ahv_a53_runtime_eligible(&state, &runtime) == AHV_A53_BAD_RUNTIME_STATE);
  line("MMU_ENABLE_SWITCH_AND_REJECTION_PASS");

  uint32_t count, operand_xor, operand_sum;
  cache_expected(&count, &operand_xor, &operand_sum);
  require(count > 0);
  /* Execute both operations once with normal EL2 policy. QEMU does not
   * model physical cache effects; later traps verify generated operands. */
  require(probe_preserved_abi((void (*)(void))ahv_a53_clean_all_enabled) == 0);
  require(probe_preserved_abi((void (*)(void))ahv_a53_clean_invalidate_all_enabled) == 0);
  for (unsigned clean = 0; clean != 2; ++clean) {
    reset_cache_counts();
    __asm__ volatile("hvc #0x6101" ::: "memory");
    int result = probe_preserved_abi(clean ? (void (*)(void))ahv_a53_clean_all_enabled
                         : (void (*)(void))ahv_a53_clean_invalidate_all_enabled);
    __asm__ volatile("hvc #0x6102" ::: "memory");
    require(result == 0);
    require(mail->count == count + NEGATIVE_CONTROL);
    require(mail->operand_xor == operand_xor && mail->operand_sum == operand_sum);
    require(mail->clean_count == (clean ? count : 0));
    require(mail->invalidate_count == (clean ? 0 : count));
  }
  line("CACHE_OPERANDS_AND_PRESERVED_ABI_PASS");

  __asm__ volatile("hvc #0x6103" ::: "memory");
  require(probe_preserved_abi(ahv_a53_wfi_idle) == 0);
  __asm__ volatile("hvc #0x6102" ::: "memory");
  require(mail->wfi_count == 1);
  line("WFI_TRAP_PRESERVED_ABI_PASS");

  /* Copy exactly the original stackless 16-byte guard to an unrelated PA.
   * C/I were enabled above: publish this new executable line correctly. */
  volatile uint32_t *copy = (volatile uint32_t *)PROBE_GUARD_COPY;
  const uint32_t *guard = (const uint32_t *)(uintptr_t)ahv_a53_reject_legacy_resume;
  for (unsigned i = 0; i != 4; ++i) { copy[i] = guard[i]; }
  uint32_t address = PROBE_GUARD_COPY;
  __asm__ volatile("mcr p15,0,%0,c7,c10,1\ndsb sy\nmcr p15,0,%0,c7,c5,1\ndsb sy\nisb"
                   :: "r"(address) : "memory");
  require(probe_guard((void (*)(void))PROBE_GUARD_COPY) == 0);
  require(mail->guard_count == 1);
  line("COPIED_UNSUPPORTED_RESUME_GUARD_PASS");

  /* EL2 records the request and returns deliberately. The watchdog VA is
   * ordinary fixture RAM: no physical watchdog or PSCI reset is invoked. */
  volatile uint32_t *sink = (volatile uint32_t *)PROBE_WDOG_SINK;
  sink[0xb0 / 4] = sink[0xb4 / 4] = sink[0xb8 / 4] = 0;
  require(probe_reset(PROBE_WDOG_SINK) == 0);
  require(mail->reset_count == 1 && mail->reset_seen_magic == 0x41485652u);
  require(sink[0xb0 / 4] == 0x14afu && sink[0xb4 / 4] == 1 && sink[0xb8 / 4] == 0x21);
  require(probe_reset(0) == 0);
  require(mail->reset_count == 2);
  line("RESET_HVC_AND_RAM_FALLBACK_PASS");
  line("A53_LIFECYCLE_CPU_PASS");
  line("QEMU_TCG_ONLY_NO_APPLE_NO_PHYSICAL_CACHE_PROOF");
  for (;;) { __asm__ volatile("nop"); }
}
