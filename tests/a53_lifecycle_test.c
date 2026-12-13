/* SPDX-License-Identifier: MIT; synthetic policy/reset fixtures only. */
#include "lifecycle.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const AhvA53Policy policy = {
  AHV_A53_LIFECYCLE_VERSION, 1u, 0u, AHV_A53_REQUIRED_ATTESTATIONS
};
static const AhvA53EntrySample sample = {
  0x410fd034u, 0x80000000u, 0xa00001d3u, 0x00c50838u,
  0x8444c004u, 0x0a200023u, AHV_A53_NATIVE_TTBCR, 0x430ff000u,
  0u, 0x33ffu, 0u, AHV_A53_EL2_RECEIPT_MAGIC
};
/* Synthetic reproduction of the twelve words observed on Cortex-A53. */
static const AhvA53EntrySample physical_a53_sample = {
  0x410fd034u, 0x80000000u, 0x600001d3u, 0x00c50838u,
  0x84448004u, 0x0a200023u, 0x00000002u, 0x5083fea8u,
  0x00000002u, 0x000033ffu, 0x00000000u, 0x41353345u
};

typedef struct
{
  unsigned drain_calls;
  unsigned request_calls;
  unsigned next_event;
  int drain_result;
  uintptr_t watchdog;
} ResetFixture;

static int drain(void *context)
{
  ResetFixture *fixture = context;
  assert(fixture->next_event == 0u);
  fixture->next_event = 1u;
  ++fixture->drain_calls;
  return fixture->drain_result;
}

static void request(void *context, uintptr_t watchdog)
{
  ResetFixture *fixture = context;
  assert(fixture->next_event == 1u);
  assert(fixture->drain_result == 0);
  fixture->next_event = 2u;
  ++fixture->request_calls;
  fixture->watchdog = watchdog;
}

static void rejected_sample(const AhvA53EntrySample *bad, AhvA53Status error)
{
  AhvA53Lifecycle state = {0};
  uint32_t value = 0x12345678u;
  assert(ahv_a53_lifecycle_init(&state, &policy, &sample) == AHV_A53_OK);
  assert(ahv_a53_lifecycle_init(&state, &policy, bad) == error);
  assert(state.ready == 0u);
  assert(ahv_a53_legacy_port_state(&state, &value) == AHV_A53_NOT_READY);
  assert(value == 0x12345678u);
}

static void hcr_swio_policy(void)
{
  const uint32_t readbacks[] = {0u, 2u};
  AhvA53RuntimeSample running = {
    physical_a53_sample.midr, physical_a53_sample.mpidr, 0x00c5383du, 2u
  };
  for (unsigned i = 0; i != sizeof(readbacks) / sizeof(readbacks[0]); ++i)
    {
      AhvA53EntrySample entry = physical_a53_sample;
      AhvA53Lifecycle state = {0};
      entry.hcr_el2 = readbacks[i];
      assert(ahv_a53_lifecycle_init(&state, &policy, &entry) == AHV_A53_OK);
      assert(memcmp(&state.entry, &entry, sizeof(entry)) == 0);
      AhvA53Lifecycle unchanged = state;
      assert(ahv_a53_runtime_eligible(&state, &running) == AHV_A53_OK);
      assert(memcmp(&state, &unchanged, sizeof(state)) == 0);
      for (unsigned bit = 0; bit != 32u; ++bit)
        {
          if (bit == 1u)
            {
              continue;
            }
          AhvA53EntrySample bad = entry;
          bad.hcr_el2 |= 1u << bit;
          rejected_sample(&bad, AHV_A53_BAD_EL2_STATE);
          AhvA53Lifecycle bad_state = state;
          bad_state.entry.hcr_el2 = bad.hcr_el2;
          unchanged = bad_state;
          assert(ahv_a53_runtime_eligible(&bad_state, &running) == AHV_A53_BAD_EL2_STATE);
          assert(memcmp(&bad_state, &unchanged, sizeof(bad_state)) == 0);
        }
    }
}

int main(void)
{
  hcr_swio_policy();
  AhvA53Lifecycle state = {0};
  uint32_t value = 0x87654321u;
  assert(ahv_a53_legacy_port_state(&state, &value) == AHV_A53_NOT_READY);
  assert(value == 0x87654321u);
  assert(ahv_a53_lifecycle_init(NULL, &policy, &sample) == AHV_A53_BAD_ARGUMENT);
  assert(ahv_a53_lifecycle_init(&state, NULL, &sample) == AHV_A53_BAD_ARGUMENT);
  assert(ahv_a53_lifecycle_init(&state, &policy, NULL) == AHV_A53_BAD_ARGUMENT);
  for (unsigned bit = 0; bit != 32u; ++bit)
    {
      AhvA53Policy bad = policy;
      bad.attestations ^= 1u << bit;
      assert(ahv_a53_lifecycle_init(&state, &bad, &sample) == AHV_A53_BAD_POLICY);
    }
  for (unsigned field = 0; field != 4u; ++field)
    {
      AhvA53Policy bad = policy;
      if (field == 0u) bad.version = 0u;
      if (field == 1u) bad.online_cpus = 0u;
      if (field == 2u) bad.online_cpus = 2u;
      if (field == 3u) bad.boot_affinity = 0x1000000u;
      assert(ahv_a53_lifecycle_init(&state, &bad, &sample) == AHV_A53_BAD_POLICY);
    }

  const uint32_t forbidden_sctlr = 0x72181187u;
  for (unsigned bit = 0; bit != 32u; ++bit)
    {
      AhvA53EntrySample bad = sample;
      if ((forbidden_sctlr & (1u << bit)) != 0u)
        {
          bad.sctlr |= 1u << bit;
          rejected_sample(&bad, AHV_A53_BAD_ENTRY_STATE);
        }
    }
  const uint32_t bad_modes[] = {0x10u, 0x1fu, 0x1au, 0x17u, 0x12u};
  for (unsigned i = 0; i != sizeof(bad_modes) / sizeof(bad_modes[0]); ++i)
    {
      AhvA53EntrySample bad = sample;
      bad.cpsr = (bad.cpsr & ~0x1fu) | bad_modes[i];
      rejected_sample(&bad, AHV_A53_BAD_ENTRY_STATE);
    }
  for (unsigned bit = 5; bit != 10u; ++bit)
    {
      AhvA53EntrySample bad = sample;
      bad.cpsr ^= 1u << bit;
      rejected_sample(&bad, AHV_A53_BAD_ENTRY_STATE);
    }
  for (unsigned i = 0; i != 15u; ++i)
    {
      AhvA53EntrySample bad = sample;
      AhvA53Status error = AHV_A53_BAD_ENTRY_STATE;
      switch (i)
        {
        case 0: bad.midr ^= 0x10000000u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 1: bad.midr ^= 0x10u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 2: bad.ctr ^= 1u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 3: bad.ctr ^= 0x10000u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 4: bad.clidr &= ~0x07000000u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 5: bad.clidr |= 0x07000000u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 6: bad.clidr &= ~7u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 7: bad.clidr &= ~0x38u; error = AHV_A53_UNSUPPORTED_CPU; break;
        case 8: bad.mpidr |= 1u; break;
        case 9: bad.sctlr &= ~0x20u; break;
        case 10: bad.sctlr &= ~0x400000u; break;
        case 11: bad.ttbcr = 0x80000002u; break;
        case 12: bad.ttbcr = 0u; break;
        case 13: bad.scratch_sp = 0u; break;
        default: bad.scratch_sp |= 4u; break;
        }
      rejected_sample(&bad, error);
    }
  for (unsigned i = 0; i != 5u; ++i)
    {
      AhvA53EntrySample bad = sample;
      if (i == 0u) bad.cptr_el2 |= 0x80000000u;
      if (i == 1u) bad.cptr_el2 |= 0x400u;
      if (i == 2u) bad.cptr_el2 |= 0x100000u;
      if (i == 3u) bad.hstr_el2 = 1u;
      if (i == 4u) bad.el2_receipt_magic = 0u;
      rejected_sample(&bad, AHV_A53_BAD_EL2_STATE);
    }

  assert(ahv_a53_lifecycle_init(&state, &policy, &sample) == AHV_A53_OK);
  assert(memcmp(&state.entry, &sample, sizeof(sample)) == 0);
  AhvA53RuntimeSample running = {sample.midr, sample.mpidr, 0x00c5383du, 2u};
  AhvA53Lifecycle unchanged = state;
  assert(ahv_a53_runtime_eligible(&state, &running) == AHV_A53_OK);
  assert(memcmp(&state, &unchanged, sizeof(state)) == 0);
  for (unsigned i = 0; i != 5u; ++i)
    {
      AhvA53RuntimeSample bad = running;
      if (i == 0u) bad.midr ^= 1u;
      if (i == 1u) bad.mpidr ^= 1u;
      if (i == 2u) bad.sctlr |= 0x20000000u;
      if (i == 3u) bad.sctlr &= ~1u;
      if (i == 4u) bad.ttbcr = 0x80000002u;
      assert(ahv_a53_runtime_eligible(&state, &bad) == AHV_A53_BAD_RUNTIME_STATE);
      assert(memcmp(&state, &unchanged, sizeof(state)) == 0);
    }
  assert(ahv_a53_legacy_port_state(&state, &value) == AHV_A53_OK);
  assert(value == 0u && state.legacy_port_queries == 1u);
  state.legacy_port_queries = UINT32_MAX;
  assert(ahv_a53_legacy_port_state(&state, &value) == AHV_A53_OK);
  assert(state.legacy_port_queries == UINT32_MAX);
  assert(ahv_a53_legacy_port_state(&state, NULL) == AHV_A53_BAD_ARGUMENT);

  ResetFixture fixture = {0};
  AhvA53ResetBackend backend = {&fixture, drain, request, 0xc0800c00u};
  for (int error = -1; error <= 1; error += 2)
    {
      fixture.next_event = 0u;
      fixture.drain_result = error;
      assert(ahv_a53_request_drained_reset(&state, &backend) == AHV_A53_DRAIN_FAILED);
      assert(fixture.next_event == 1u && fixture.request_calls == 0u);
    }
  assert(state.drain_failures == 2u && state.reset_attempts == 2u);
  fixture.drain_result = 0;
  fixture.next_event = 0u;
  assert(ahv_a53_request_drained_reset(&state, &backend) == AHV_A53_RESET_RETURNED);
  assert(fixture.next_event == 2u && fixture.request_calls == 1u);
  assert(fixture.watchdog == backend.watchdog_va && state.reset_returns == 1u);
  for (unsigned i = 0; i != 4u; ++i)
    {
      AhvA53ResetBackend bad = backend;
      if (i == 0u) bad.drain = NULL;
      if (i == 1u) bad.request = NULL;
      if (i == 2u) bad.watchdog_va |= 1u;
      if (i == 3u) bad.watchdog_va = 0xffffffb0u;
      assert(ahv_a53_request_drained_reset(&state, &bad) == AHV_A53_BAD_ARGUMENT);
    }
  assert(fixture.drain_calls == 3u && fixture.request_calls == 1u);
  state.reset_attempts = state.drain_failures = UINT32_MAX;
  fixture.next_event = 0u;
  fixture.drain_result = -1;
  assert(ahv_a53_request_drained_reset(&state, &backend) == AHV_A53_DRAIN_FAILED);
  assert(state.reset_attempts == UINT32_MAX && state.drain_failures == UINT32_MAX);
  assert(ahv_a53_lifecycle_init(&state, NULL, &sample) == AHV_A53_BAD_ARGUMENT);
  assert(ahv_a53_runtime_eligible(&state, &running) == AHV_A53_NOT_READY);
  assert(ahv_a53_request_drained_reset(&state, &backend) == AHV_A53_NOT_READY);
  puts("A53 lifecycle policy, absent port and drained reset: PASS");
  return 0;
}
