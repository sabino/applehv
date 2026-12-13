/* SPDX-License-Identifier: MIT */
#include "lifecycle.h"

#include <stddef.h>
#include <stdint.h>

#define AHV_A53_READY 0x4135334cu
#define AHV_A53_MIDR_MASK 0xff00fff0u
#define AHV_A53_MIDR 0x4100d030u
#define AHV_A53_SCTLR_RES1 0x00c00818u
#define AHV_A53_COLD_SCTLR_CLEAR 0x72181187u
#define AHV_A53_HCR_SWIO_RES1 (1u << 1)

_Static_assert(offsetof(AhvA53EntrySample, scratch_sp) == 28u,
               "A32 sample layout changed");
_Static_assert(offsetof(AhvA53EntrySample, hcr_el2) == 32u,
               "EL2 sample must follow the A32 capture");
_Static_assert(offsetof(AhvA53EntrySample, el2_receipt_magic) == 44u,
               "EL2 ready marker layout changed");

static void increment(uint32_t *value)
{
  if (*value != UINT32_MAX)
    {
      ++*value;
    }
}

static AhvA53Status finish(AhvA53Lifecycle *state, AhvA53Status status)
{
  if (state != NULL)
    {
      state->last_status = status;
    }
  return status;
}

AhvA53Status ahv_a53_lifecycle_init(AhvA53Lifecycle *state,
                                   const AhvA53Policy *policy,
                                   const AhvA53EntrySample *sample)
{
  if (state == NULL)
    {
      return AHV_A53_BAD_ARGUMENT;
    }
  state->ready = 0u;
  if (policy == NULL || sample == NULL)
    {
      return finish(state, AHV_A53_BAD_ARGUMENT);
    }
  if (policy->version != AHV_A53_LIFECYCLE_VERSION ||
      policy->online_cpus != 1u || policy->boot_affinity > 0x00ffffffu ||
      policy->attestations != AHV_A53_REQUIRED_ATTESTATIONS)
    {
      return finish(state, AHV_A53_BAD_POLICY);
    }
  if ((sample->midr & AHV_A53_MIDR_MASK) != AHV_A53_MIDR ||
      (sample->ctr & 0xfu) != 4u || ((sample->ctr >> 16) & 0xfu) != 4u)
    {
      return finish(state, AHV_A53_UNSUPPORTED_CPU);
    }
  uint32_t loc = (sample->clidr >> 24) & 7u;
  uint32_t l1 = sample->clidr & 7u;
  uint32_t l2 = (sample->clidr >> 3) & 7u;
  if (loc < 1u || loc > 2u || l1 < 2u || l1 > 4u ||
      (loc == 2u && (l2 < 2u || l2 > 4u)))
    {
      return finish(state, AHV_A53_UNSUPPORTED_CPU);
    }
  if ((sample->mpidr & 0x00ffffffu) != policy->boot_affinity ||
      (sample->cpsr & 0x3ffu) != 0x1d3u ||
      (sample->sctlr & AHV_A53_COLD_SCTLR_CLEAR) != 0u ||
      (sample->sctlr & AHV_A53_SCTLR_RES1) != AHV_A53_SCTLR_RES1 ||
      (sample->sctlr & 0x20u) == 0u ||
      sample->ttbcr != AHV_A53_NATIVE_TTBCR ||
      sample->scratch_sp == 0u || (sample->scratch_sp & 7u) != 0u)
    {
      return finish(state, AHV_A53_BAD_ENTRY_STATE);
    }
  /* A53 HCR.SWIO is RES1 (DDI 0500E, 4.3.36); all other HCR bits must be
   * clear. Retain the actual receipt, including the model's zero readback.
   * CPTR's RES1 bits are ignored; FP/CPACR access must not trap to EL2. */
  if (sample->el2_receipt_magic != AHV_A53_EL2_RECEIPT_MAGIC ||
      (sample->hcr_el2 & ~AHV_A53_HCR_SWIO_RES1) != 0u ||
      (sample->cptr_el2 & 0x80100400u) != 0u || sample->hstr_el2 != 0u)
    {
      return finish(state, AHV_A53_BAD_EL2_STATE);
    }
  state->policy = *policy;
  state->entry = *sample;
  state->legacy_port_queries = 0u;
  state->reset_attempts = 0u;
  state->drain_failures = 0u;
  state->reset_returns = 0u;
  state->ready = AHV_A53_READY;
  return finish(state, AHV_A53_OK);
}

AhvA53Status ahv_a53_legacy_port_state(AhvA53Lifecycle *state, uint32_t *value)
{
  if (state == NULL || value == NULL)
    {
      return finish(state, AHV_A53_BAD_ARGUMENT);
    }
  if (state->ready != AHV_A53_READY)
    {
      return finish(state, AHV_A53_NOT_READY);
    }
  *value = 0u; /* Explicit absent peripheral-port policy, not a CP15 read. */
  increment(&state->legacy_port_queries);
  return finish(state, AHV_A53_OK);
}

AhvA53Status ahv_a53_runtime_eligible(const AhvA53Lifecycle *state,
                                     const AhvA53RuntimeSample *sample)
{
  if (state == NULL || sample == NULL)
    {
      return AHV_A53_BAD_ARGUMENT;
    }
  if (state->ready != AHV_A53_READY ||
      state->policy.version != AHV_A53_LIFECYCLE_VERSION ||
      state->policy.online_cpus != 1u ||
      state->policy.attestations != AHV_A53_REQUIRED_ATTESTATIONS)
    {
      return AHV_A53_NOT_READY;
    }
  if (sample->midr != state->entry.midr ||
      (sample->mpidr & 0x00ffffffu) != state->policy.boot_affinity ||
      sample->ttbcr != AHV_A53_NATIVE_TTBCR ||
      (sample->sctlr & ~0x00c5383du) != 0u ||
      (sample->sctlr & 0x00c0183du) != 0x00c0183du)
    {
      return AHV_A53_BAD_RUNTIME_STATE;
    }
  if (state->entry.el2_receipt_magic != AHV_A53_EL2_RECEIPT_MAGIC ||
      (state->entry.hcr_el2 & ~AHV_A53_HCR_SWIO_RES1) != 0u ||
      (state->entry.cptr_el2 & 0x80100400u) != 0u ||
      state->entry.hstr_el2 != 0u)
    {
      return AHV_A53_BAD_EL2_STATE;
    }
  return AHV_A53_OK;
}

AhvA53Status ahv_a53_request_drained_reset(AhvA53Lifecycle *state,
                                          const AhvA53ResetBackend *backend)
{
  if (state == NULL || backend == NULL || backend->drain == NULL ||
      backend->request == NULL || (backend->watchdog_va & 3u) != 0u ||
      backend->watchdog_va > (uintptr_t)(UINT32_MAX - 0xbbu))
    {
      return finish(state, AHV_A53_BAD_ARGUMENT);
    }
  if (state->ready != AHV_A53_READY)
    {
      return finish(state, AHV_A53_NOT_READY);
    }
  increment(&state->reset_attempts);
  if (backend->drain(backend->context) != 0)
    {
      increment(&state->drain_failures);
      return finish(state, AHV_A53_DRAIN_FAILED);
    }
  /* The actual native backend executes DSB before its HVC/MMIO. A callback
   * return cannot mean reset success; it is a separately reported failure. */
  backend->request(backend->context, backend->watchdog_va);
  increment(&state->reset_returns);
  return finish(state, AHV_A53_RESET_RETURNED);
}
